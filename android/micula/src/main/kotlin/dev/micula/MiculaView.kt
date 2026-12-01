package dev.micula

import android.content.Context
import android.content.res.Configuration
import android.graphics.Canvas
import android.graphics.Rect
import android.graphics.RectF
import android.os.Bundle
import android.os.Looper
import android.provider.Settings
import android.util.AttributeSet
import android.view.*
import android.view.inputmethod.InputMethodManager
import android.view.accessibility.AccessibilityEvent
import android.view.accessibility.AccessibilityNodeInfo
import android.view.accessibility.AccessibilityNodeProvider
import android.widget.EditText
import android.text.Editable
import android.text.TextWatcher
import java.io.File

/** A normal Android ViewGroup backed by Micula's C++ retained widget tree.
 * All methods, nodes and callbacks belong to the Android UI thread.
 * Call close() when its owning Activity/Fragment is destroyed, not on temporary detach.
 */
class MiculaView @JvmOverloads constructor(context: Context, attrs: AttributeSet? = null) : ViewGroup(context, attrs), AutoCloseable {
    companion object { init { Native.init(CanvasBackend::class.java) } }
    private val backend = CanvasBackend()
    internal var surface: Long = Native.create(
        resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES,
        Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f) != 0f)
        private set
    private val listeners = mutableMapOf<Int, (Int, Float) -> Unit>()
    private val fields = mutableMapOf<Int, EditText>()
    private val paintedFields=mutableSetOf<Int>()
    private val fieldBoxes=mutableMapOf<Int,FloatArray>()
    private var velocity: VelocityTracker? = null
    private var pointer = -1
    private var lastFrame = 0L
    private val frame = Runnable { invalidate() }
    private var dark = resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES
    private var followsSystemTheme = true
    private var accessibilityFocus = View.NO_ID
    private var semanticCache = emptyList<DoubleArray>()
    /** UI-thread draw completion observer: start time and CPU draw duration in
     * nanoseconds. Counts actual Micula draws, not display refreshes/GPU presents.
     * Observing frames does not request additional frames.
     */
    var onFrameRendered: ((Long, Long) -> Unit)? = null

    init {
        Native.bind(surface,this)
        setWillNotDraw(false); isFocusableInTouchMode = true; importantForAccessibility = IMPORTANT_FOR_ACCESSIBILITY_YES
        setBackgroundColor(if (dark) 0xff202020.toInt() else 0xfff3f3f3.toInt())
    }
    internal fun checkOpen() {
        check(Looper.myLooper() == Looper.getMainLooper()) { "Micula belongs to the Android UI thread" }
        check(surface != 0L) { "MiculaView is closed" }
    }
    fun setContent(build: MiculaScope.() -> Unit) {
        checkOpen(); removeCallbacks(frame); velocity?.recycle(); velocity = null; pointer = -1
        dismissKeyboard()
        listeners.clear(); fields.clear(); semanticCache=emptyList(); accessibilityFocus=View.NO_ID
        removeAllViews(); Native.clear(surface)
        MiculaScope(this, 1).build(); lastFrame = 0; invalidate()
        sendAccessibilityEvent(AccessibilityEvent.TYPE_WINDOW_CONTENT_CHANGED)
    }
    /** Mount a C++ Application registered by the app's native sources. */
    fun setApplication(name: String, resourceDirectory: File = context.filesDir) {
        checkOpen();dismissKeyboard();removeCallbacks(frame)
        listeners.clear();fields.clear();removeAllViews();semanticCache=emptyList()
        val locale=resources.configuration.locales[0].toLanguageTag()
        Native.mount(surface,name,arrayOf(context.filesDir.absolutePath,context.cacheDir.absolutePath,
            resourceDirectory.absolutePath,locale))
        lastFrame=0;invalidate()
    }
    fun resumeApplication(resumed: Boolean) {
        checkOpen();Native.resume(surface,resumed)
        if(resumed){lastFrame=0;invalidate()}else removeCallbacks(frame)
    }
    fun setDarkTheme(enabled: Boolean) {
        checkOpen(); followsSystemTheme = false; applyTheme(enabled)
    }
    fun followSystemTheme() {
        checkOpen(); followsSystemTheme = true
        applyTheme(resources.configuration.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES)
    }
    /** Use an app-owned icon font with Micula's glyph code points. Null restores
     * the built-in vector subset. Keep the file available until close(); use a
     * new path when replacing its contents. This setting survives setContent().
     */
    fun setIconFont(file: File?) {
        checkOpen()
        val path=file?.canonicalPath.orEmpty()
        if(file!=null) CanvasBackend.loadIconFont(path)
        update(1,21,text=path)
    }
    private fun applyTheme(enabled: Boolean) {
        dark = enabled; Native.update(surface, 1, 20, "", if (enabled) 1f else 0f)
        setBackgroundColor(if (enabled) 0xff202020.toInt() else 0xfff3f3f3.toInt())
        fields.values.forEach { styleField(it) }; invalidate()
    }
    override fun onConfigurationChanged(config: Configuration) {
        super.onConfigurationChanged(config)
        if (surface != 0L && followsSystemTheme) applyTheme(config.uiMode and Configuration.UI_MODE_NIGHT_MASK == Configuration.UI_MODE_NIGHT_YES)
    }
    internal fun add(parent: Int, type: Int, text: String = "", detail: String = "", options: Array<String> = emptyArray(), value: Float = 0f, min: Float = 0f, max: Float = 1f, step: Float = .01f): Int {
        checkOpen(); require(value.isFinite() && min.isFinite() && max.isFinite() && step.isFinite())
        val id = Native.add(surface, parent, type, text, detail, options, value, min, max, step)
        invalidate(); return id
    }
    internal fun update(id: Int, property: Int, text: String = "", value: Float = 0f) {
        checkOpen(); require(value.isFinite()); Native.update(surface, id, property, text, value); invalidate()
    }
    internal fun listen(id: Int, callback: (Int, Float) -> Unit) { listeners[id] = callback }
    /** End editing and ask the active IME to hide, including hardware-keyboard candidate UI. */
    fun dismissKeyboard() {
        checkOpen()
        val edit=fields.values.firstOrNull {it.hasFocus()} ?: return
        val token=edit.windowToken
        edit.clearFocus();requestFocus()
        (context.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).hideSoftInputFromWindow(token,0)
    }
    internal fun nodeBounds(id: Int): RectF {
        checkOpen();val b=Native.bounds(surface,id);val d=resources.displayMetrics.density
        return RectF(b[0]*d+paddingLeft,b[1]*d+paddingTop,b[2]*d+paddingLeft,b[3]*d+paddingTop)
    }
    private fun deliverEvents() {
        if (surface == 0L) return
        val events = Native.events(surface)
        for (i in events.indices step 3) {
            if (surface == 0L) break
            listeners[events[i].toInt()]?.invoke(events[i + 1].toInt(), events[i + 2].toFloat())
        }
    }
    private fun styleField(edit: EditText) {
        edit.setTextColor(if (dark) 0xffeeeeee.toInt() else 0xff202020.toInt())
        edit.setHintTextColor(if (dark) 0xffa0a0a0.toInt() else 0xff606060.toInt())
        // The shared Painter draws the Fluent frame below this native editor.
        edit.background = null
    }
    internal fun field(id: Int, text: String, hint: String, changed: (String) -> Unit): EditText {
        val edit = EditText(context).apply {
            setSingleLine(true); setTextSize(14f); setText(text); this.hint = hint; contentDescription = hint
            minimumHeight=0; minHeight=0
            val pad = (12 * resources.displayMetrics.density).toInt(); setPadding(pad, 0, pad, 0)
        }
        styleField(edit)
        edit.setOnFocusChangeListener {_,focused ->
            fieldFocus(id,focused)
            if(!focused) post {
                // Moving to another editor should keep the keyboard available.
                if(rootView.findFocus()?.onCheckIsTextEditor()!=true)
                    (context.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager)
                        .hideSoftInputFromWindow(windowToken,0)
            }
        }
        edit.addTextChangedListener(object : TextWatcher {
            override fun beforeTextChanged(s: CharSequence?, start: Int, count: Int, after: Int) {}
            override fun onTextChanged(s: CharSequence?, start: Int, before: Int, count: Int) { changed(s.toString()) }
            override fun afterTextChanged(s: Editable?) {}
        })
        fields[id] = edit; addView(edit, LayoutParams(0, 0)); return edit
    }
    override fun onMeasure(widthMeasureSpec: Int, heightMeasureSpec: Int) {
        setMeasuredDimension(resolveSize(suggestedMinimumWidth, widthMeasureSpec), resolveSize(suggestedMinimumHeight, heightMeasureSpec))
    }
    override fun onLayout(changed: Boolean, l: Int, t: Int, r: Int, b: Int) { placeFields() }
    // Native controls participate in C++ paint order, so a flyout or dialog can
    // cover an EditText. Android still owns the child's IME, selection and input.
    override fun dispatchDraw(canvas: Canvas) {}
    fun drawNativeField(canvas: Canvas, id: Int) {
        val edit=fields[id] ?: return
        paintedFields.add(id)
        placeField(id,edit)
        if (edit.visibility == VISIBLE) drawChild(canvas,edit,drawingTime)
    }
    internal fun ownsCppField(id:Int,edit:CppEditText):Boolean=fields[id]===edit
    internal fun fieldFocus(id:Int,focused:Boolean){
        if(surface==0L)return
        Native.fieldFocus(surface,id,focused);invalidate()
    }
    internal fun hideCppKeyboard(){post {
        if(rootView.findFocus()?.onCheckIsTextEditor()!=true)
            (context.getSystemService(Context.INPUT_METHOD_SERVICE) as InputMethodManager).hideSoftInputFromWindow(windowToken,0)
    }}
    fun syncCppField(id:Int,revision:Long,body:String?,hint:String,family:String,file:String,runs:IntArray,state:FloatArray){
        val edit=fields[id] as? CppEditText ?: CppEditText(this,id).also {
            styleField(it);fields[id]=it;addView(it,LayoutParams(0,0))
        }
        val box=Native.bounds(surface,id)
        fieldBoxes[id]=box
        edit.sync(revision,body,hint,family,file,runs,state)
    }
    private fun placeFields(afterDraw:Boolean=false) {
        if (surface == 0L) return
        fields.toMap().forEach { (id, edit) ->
            if(!afterDraw)placeField(id,edit)
            else if(id !in paintedFields){
                if(edit.hasFocus())dismissKeyboard()
                edit.visibility=INVISIBLE
            }
        }
    }
    private fun placeField(id: Int, edit: EditText) {
            val density = resources.displayMetrics.density
            val box = fieldBoxes[id] ?: Native.bounds(surface, id)
            val l = (box[0] * density).toInt()+paddingLeft; val t = (box[1] * density).toInt()+paddingTop
            val r = (box[2] * density).toInt()+paddingLeft; val b = (box[3] * density).toInt()+paddingTop
            val shown=box[8] != 0f && r > l && b > t
            if(!shown && edit.hasFocus()) dismissKeyboard()
            edit.visibility = if (shown) VISIBLE else INVISIBLE
            if(!shown)return
            val w=(r-l).coerceAtLeast(0)
            if(edit.measuredWidth!=w||edit.measuredHeight!=b-t||edit.isLayoutRequested)
                edit.measure(MeasureSpec.makeMeasureSpec(w, MeasureSpec.EXACTLY), MeasureSpec.makeMeasureSpec((b-t).coerceAtLeast(0), MeasureSpec.EXACTLY))
            if(edit.left!=l||edit.top!=t||edit.right!=l+w||edit.bottom!=b||edit.isLayoutRequested)
                edit.layout(l,t,l+w,b)
            (edit as? CppEditText)?.placed()
            edit.clipBounds = Rect(((box[4]*density).toInt()+paddingLeft-l).coerceAtLeast(0),
                ((box[5]*density).toInt()+paddingTop-t).coerceAtLeast(0),
                minOf((box[6]*density).toInt()+paddingLeft,r)-l,
                minOf((box[7]*density).toInt()+paddingTop,b)-t)
    }
    override fun onDraw(canvas: Canvas) {
        super.onDraw(canvas); if (surface == 0L) return
        val density = resources.displayMetrics.density
        val now = System.nanoTime(); val dt = if (lastFrame == 0L) 0f else (now-lastFrame)/1e9f; lastFrame = now
        paintedFields.clear();fieldBoxes.clear()
        val saved = canvas.save(); backend.begin(canvas, density, this)
        val delay = Native.draw(surface, backend, (width-paddingLeft-paddingRight)/density,
            (height-paddingTop-paddingBottom)/density, dt, resources.configuration.fontScale)
        canvas.restoreToCount(saved)
        fieldBoxes.clear()
        placeFields(afterDraw=true)
        val flat = Native.semantics(surface)
        semanticCache = flat.asList().chunked(10).map { it.toDoubleArray() }
        deliverEvents(); removeCallbacks(frame)
        if (surface != 0L && delay >= 0 && isShown) {
            // Animation follows vsync. Waiting another 16ms after the CPU draw
            // can miss the next refresh once a heavier page takes a few ms.
            if(delay<=16)postOnAnimation(frame) else postDelayed(frame,delay.toLong())
        }
        onFrameRendered?.invoke(now,System.nanoTime()-now)
    }
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (surface == 0L) return false
        val density = resources.displayMetrics.density
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN -> {
                requestFocus(); pointer = event.getPointerId(0); velocity?.recycle(); velocity = VelocityTracker.obtain()
                velocity?.addMovement(event)
                Native.touch(surface, 0, (event.x-paddingLeft)/density, (event.y-paddingTop)/density, 0f, 0f)
                parent?.requestDisallowInterceptTouchEvent(true)
            }
            MotionEvent.ACTION_MOVE -> {
                val index = event.findPointerIndex(pointer); if (index < 0) return true
                velocity?.addMovement(event)
                Native.touch(surface, 1, (event.getX(index)-paddingLeft)/density, (event.getY(index)-paddingTop)/density, 0f, 0f)
            }
            MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL, MotionEvent.ACTION_POINTER_UP -> {
                if (event.actionMasked == MotionEvent.ACTION_POINTER_UP && event.getPointerId(event.actionIndex) != pointer) return true
                if (pointer < 0) return true
                velocity?.addMovement(event); velocity?.computeCurrentVelocity(1000)
                val index = event.findPointerIndex(pointer).coerceAtLeast(0)
                Native.touch(surface, if (event.actionMasked == MotionEvent.ACTION_UP) 2 else 3,
                    (event.getX(index)-paddingLeft)/density, (event.getY(index)-paddingTop)/density,
                    (velocity?.getXVelocity(pointer) ?: 0f)/density, (velocity?.getYVelocity(pointer) ?: 0f)/density)
                velocity?.recycle(); velocity = null; pointer = -1
                parent?.requestDisallowInterceptTouchEvent(false)
                if (event.actionMasked == MotionEvent.ACTION_UP) performClick()
            }
        }
        deliverEvents(); invalidate(); return true
    }
    override fun onInterceptTouchEvent(event: MotionEvent): Boolean {
        if (surface == 0L || event.actionMasked != MotionEvent.ACTION_DOWN) return false
        val d=resources.displayMetrics.density
        // An EditText visually covered by a C++ flyout must not steal its touch.
        val intercept=Native.hitField(surface,(event.x-paddingLeft)/d,(event.y-paddingTop)/d)==0
        if(intercept) dismissKeyboard()
        return intercept
    }
    private fun isPointerHover(event: MotionEvent): Boolean =
        event.isFromSource(InputDevice.SOURCE_STYLUS) || event.isFromSource(InputDevice.SOURCE_MOUSE) ||
            (event.pointerCount>0 && when(event.getToolType(0)) {
                MotionEvent.TOOL_TYPE_STYLUS,MotionEvent.TOOL_TYPE_ERASER,MotionEvent.TOOL_TYPE_MOUSE -> true
                else -> false
            })

    override fun onGenericMotionEvent(event: MotionEvent): Boolean {
        if(surface!=0L && event.actionMasked==MotionEvent.ACTION_SCROLL &&
            event.isFromSource(InputDevice.SOURCE_CLASS_POINTER)) {
            val notches=event.getAxisValue(MotionEvent.AXIS_VSCROLL)
            if(notches.isFinite() && notches!=0f) {
                val d=resources.displayMetrics.density
                val shift=event.metaState and KeyEvent.META_SHIFT_MASK != 0
                val handled=Native.wheel(surface,(event.x-paddingLeft)/d,(event.y-paddingTop)/d,notches,shift)
                deliverEvents();invalidate()
                if(handled)return true
            }
        }
        return super.onGenericMotionEvent(event)
    }

    override fun onInterceptHoverEvent(event: MotionEvent): Boolean {
        if(surface==0L || !isPointerHover(event))return super.onInterceptHoverEvent(event)
        val d=resources.displayMetrics.density
        // Keep native editors' own hover; a C++ popup covering one takes priority.
        val nativeField=Native.hitField(surface,(event.x-paddingLeft)/d,(event.y-paddingTop)/d)!=0
        if(nativeField){
            Native.hover(surface,event.actionMasked!=MotionEvent.ACTION_HOVER_EXIT,
                (event.x-paddingLeft)/d,(event.y-paddingTop)/d)
            invalidate()
        }
        return !nativeField
    }
    override fun onHoverEvent(event: MotionEvent): Boolean {
        if(surface==0L || !isPointerHover(event))return super.onHoverEvent(event)
        when(event.actionMasked) {
            MotionEvent.ACTION_HOVER_ENTER,MotionEvent.ACTION_HOVER_MOVE,MotionEvent.ACTION_HOVER_EXIT -> {
                val d=resources.displayMetrics.density
                Native.hover(surface,event.actionMasked!=MotionEvent.ACTION_HOVER_EXIT,
                    (event.x-paddingLeft)/d,(event.y-paddingTop)/d)
                deliverEvents();invalidate();return true
            }
        }
        return super.onHoverEvent(event)
    }
    override fun onWindowFocusChanged(hasWindowFocus: Boolean) {
        super.onWindowFocusChanged(hasWindowFocus)
        if(surface!=0L)fields.forEach { (id,edit)->if(edit.hasFocus())fieldFocus(id,hasWindowFocus) }
        if(!hasWindowFocus && surface!=0L){Native.hover(surface,false,0f,0f);invalidate()}
    }
    override fun performClick(): Boolean { super.performClick(); return true }
    override fun onKeyDown(keyCode: Int, event: KeyEvent): Boolean {
        val key = when (keyCode) { KeyEvent.KEYCODE_DPAD_LEFT -> 37; KeyEvent.KEYCODE_DPAD_UP -> 38
            KeyEvent.KEYCODE_DPAD_RIGHT -> 39; KeyEvent.KEYCODE_DPAD_DOWN -> 40
            KeyEvent.KEYCODE_ENTER, KeyEvent.KEYCODE_DPAD_CENTER -> 13; KeyEvent.KEYCODE_SPACE -> 32
            KeyEvent.KEYCODE_ESCAPE, KeyEvent.KEYCODE_BACK -> 27; else -> 0 }
        if (surface != 0L && key != 0 && Native.key(surface, key)) { deliverEvents(); invalidate(); return true }
        return super.onKeyDown(keyCode, event)
    }
    override fun onDetachedFromWindow() {
        removeCallbacks(frame); lastFrame = 0
        velocity?.recycle(); velocity = null
        if (surface != 0L) {
            Native.hover(surface,false,0f,0f)
            Native.touch(surface,3,0f,0f,0f,0f)
        }
        super.onDetachedFromWindow()
    }
    override fun onAttachedToWindow() { super.onAttachedToWindow(); lastFrame = 0; invalidate() }
    override fun close() {
        check(Looper.myLooper() == Looper.getMainLooper())
        if (surface == 0L) return
        dismissKeyboard()
        removeCallbacks(frame); velocity?.recycle(); velocity = null
        Native.destroy(surface); surface = 0
        onFrameRendered=null
        listeners.clear(); fields.clear(); semanticCache = emptyList(); removeAllViews()
    }
    private val provider = object : AccessibilityNodeProvider() {
        override fun createAccessibilityNodeInfo(id: Int): AccessibilityNodeInfo? {
            if (surface == 0L) return null
            if (id == View.NO_ID) return AccessibilityNodeInfo.obtain(this@MiculaView).also {
                this@MiculaView.onInitializeAccessibilityNodeInfo(it)
                fields.values.filter {it.visibility==VISIBLE}.forEach { edit -> it.addChild(edit) }
                semanticCache.forEach { node -> it.addChild(this@MiculaView,node[0].toInt()) }
            }
            val node = semanticCache.find { it[0].toInt() == id } ?: return null
            return AccessibilityNodeInfo.obtain().apply {
                setSource(this@MiculaView,id); setParent(this@MiculaView); packageName = context.packageName
                className = when(node[1].toInt()) { 50000 -> "android.widget.Button"; 50002 -> "android.widget.CheckBox"; 50007 -> "android.widget.RadioButton"; 50015 -> "android.widget.SeekBar"; else -> "android.view.View" }
                text = Native.label(surface,id); isEnabled = node[6] != 0.0; isVisibleToUser = true; isFocusable = true
                isCheckable = node[8] >= 0; isChecked = node[8] > 0; isAccessibilityFocused = accessibilityFocus == id
                isSelected = node[1].toInt()==50007 && node[9]>0
                val d = resources.displayMetrics.density
                val box = Rect((node[2]*d).toInt()+paddingLeft,(node[3]*d).toInt()+paddingTop,(node[4]*d).toInt()+paddingLeft,(node[5]*d).toInt()+paddingTop)
                setBoundsInParent(box); val location = IntArray(2); getLocationOnScreen(location); box.offset(location[0],location[1]); setBoundsInScreen(box)
                if (node[7] != 0.0 || isCheckable) addAction(AccessibilityNodeInfo.AccessibilityAction.ACTION_CLICK)
                addAction(if(isAccessibilityFocused) AccessibilityNodeInfo.AccessibilityAction.ACTION_CLEAR_ACCESSIBILITY_FOCUS else AccessibilityNodeInfo.AccessibilityAction.ACTION_ACCESSIBILITY_FOCUS)
            }
        }
        override fun performAction(id: Int, action: Int, args: Bundle?): Boolean {
            if (surface == 0L || semanticCache.none { it[0].toInt() == id }) return false
            when(action) {
                AccessibilityNodeInfo.ACTION_CLICK -> { Native.activate(surface,id); deliverEvents(); invalidate() }
                AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS -> accessibilityFocus = id
                AccessibilityNodeInfo.ACTION_CLEAR_ACCESSIBILITY_FOCUS -> accessibilityFocus = View.NO_ID
                else -> return false
            }
            val event = AccessibilityEvent.obtain(if(action == AccessibilityNodeInfo.ACTION_CLICK) AccessibilityEvent.TYPE_VIEW_CLICKED else
                if(action == AccessibilityNodeInfo.ACTION_ACCESSIBILITY_FOCUS) AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUSED else AccessibilityEvent.TYPE_VIEW_ACCESSIBILITY_FOCUS_CLEARED)
            event.setSource(this@MiculaView,id); event.packageName = context.packageName
            parent?.requestSendAccessibilityEvent(this@MiculaView,event); return true
        }
    }
    override fun getAccessibilityNodeProvider(): AccessibilityNodeProvider = provider
}
