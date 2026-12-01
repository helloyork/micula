package dev.micula

import android.graphics.Typeface
import android.text.Editable
import android.text.SpannableString
import android.text.TextWatcher
import android.text.TextPaint
import android.text.style.ForegroundColorSpan
import android.text.style.StyleSpan
import android.text.style.UnderlineSpan
import android.text.style.ScaleXSpan
import android.view.Gravity
import android.view.MotionEvent
import android.view.VelocityTracker
import android.view.ViewConfiguration
import android.view.View
import android.view.inputmethod.EditorInfo
import android.widget.EditText
import android.widget.OverScroller
import android.util.TypedValue

/** System text services for a C++ TextBox; indices at this boundary are UTF-16. */
internal class CppEditText(private val host: MiculaView,private val node: Int):EditText(host.context) {
    private var ready=false
    private var seenRevision=0L
    private var syncing=false
    private var desiredScrollX=0
    private var desiredScrollY=0
    private var desiredBottom=false
    private var desiredAnchor=0
    private var desiredCaret=0
    private var pending=false
    private var preservingViewport=false
    private var wasReadOnly: Boolean?=null
    private var multiline=false
    private var wordWrap=true
    private var kinetic:OverScroller?=null
    private var flingFrame:Runnable?=null
    private var velocity:VelocityTracker?=null
    private var panning=false
    private var downX=0f
    private var downY=0f
    private var lastY=0f
    private val touchConfig=ViewConfiguration.get(host.context)
    private var configurationKey=""
    private val editableKeyListener=keyListener
    init {
        kinetic=OverScroller(context)
        flingFrame=object:Runnable{override fun run(){
            if(host.surface==0L||!host.ownsCppField(node,this@CppEditText)||visibility!=View.VISIBLE)return
            if(kinetic?.computeScrollOffset()==true){
                scrollTo(scrollX,kinetic!!.currY.coerceIn(0,scrollEnd()))
                host.invalidate()
                if(kinetic?.isFinished==false)host.postOnAnimation(this)
            }
        }}
        minimumHeight=0;minHeight=0;gravity=Gravity.TOP or Gravity.START
        addTextChangedListener(object:TextWatcher {
            override fun beforeTextChanged(s:CharSequence?,start:Int,count:Int,after:Int){}
            override fun onTextChanged(s:CharSequence?,start:Int,before:Int,count:Int){report(true)}
            override fun afterTextChanged(s:Editable?){}
        })
        setOnEditorActionListener {_,action,_ ->
            if(action==EditorInfo.IME_ACTION_DONE){report(false,true);host.dismissKeyboard();true}else false
        }
        setOnFocusChangeListener {_,focused ->
            host.fieldFocus(node,focused)
            if(!focused){report(false,true);host.hideCppKeyboard()}
        }
        ready=true
    }
    override fun onSelectionChanged(start:Int,end:Int){super.onSelectionChanged(start,end);report(false)}
    override fun onScrollChanged(l:Int,t:Int,oldl:Int,oldt:Int){super.onScrollChanged(l,t,oldl,oldt);report(false)}
    override fun bringPointIntoView(offset:Int):Boolean {
        // A C++ log refresh restores a logical selection which may deliberately
        // be off screen. TextView's deferred caret reveal must not move its reader.
        if(preservingViewport||panning||kinetic?.isFinished==false)return false
        return super.bringPointIntoView(offset)
    }
    override fun onPreDraw():Boolean {
        try{return super.onPreDraw()}finally{preservingViewport=false}
    }
    override fun onMeasure(widthMeasureSpec:Int,heightMeasureSpec:Int){
        // TextView.onMeasure also compares the viewport's ellipsis width, even
        // with horizontal scrolling and no ellipsis. Avoid that width-only
        // rebuild. Text/style/font changes still request normal measurement;
        // the View itself always reports its current, real viewport size.
        if(multiline&&!wordWrap&&ellipsize==null&&layout!=null&&!isLayoutRequested&&
            MeasureSpec.getMode(widthMeasureSpec)==MeasureSpec.EXACTLY&&
            MeasureSpec.getMode(heightMeasureSpec)==MeasureSpec.EXACTLY){
            setMeasuredDimension(MeasureSpec.getSize(widthMeasureSpec),MeasureSpec.getSize(heightMeasureSpec))
        }else super.onMeasure(widthMeasureSpec,heightMeasureSpec)
    }
    private fun scrollEnd()=((layout?.height ?: 0)-height+compoundPaddingTop+compoundPaddingBottom).coerceAtLeast(0)
    private fun stopMotion(){flingFrame?.let{host.removeCallbacks(it)};kinetic?.abortAnimation();velocity?.recycle();velocity=null;panning=false}
    override fun onDetachedFromWindow(){stopMotion();super.onDetachedFromWindow()}
    override fun onVisibilityChanged(changedView:View,visibility:Int){
        if(visibility!=View.VISIBLE)stopMotion()
        super.onVisibilityChanged(changedView,visibility)
    }
    override fun onTouchEvent(event:MotionEvent):Boolean {
        // Native text selection stays available to long presses, handles, pens
        // and mice. A quick vertical finger drag pans a read-only multiline log.
        if(wasReadOnly==true&&multiline&&isEnabled&&event.pointerCount==1&&
            event.getToolType(0)==MotionEvent.TOOL_TYPE_FINGER){
            when(event.actionMasked){
                MotionEvent.ACTION_DOWN->{
                    stopMotion();downX=event.x;downY=event.y;lastY=event.y
                    velocity=VelocityTracker.obtain().also{it.addMovement(event)}
                }
                MotionEvent.ACTION_MOVE->{
                    velocity?.addMovement(event)
                    val dy=event.y-downY;val dx=event.x-downX
                    if(!panning&&event.eventTime-event.downTime<ViewConfiguration.getLongPressTimeout()&&
                        kotlin.math.abs(dy)>touchConfig.scaledTouchSlop&&kotlin.math.abs(dy)>kotlin.math.abs(dx)&&scrollEnd()>0){
                        val previous=scrollY
                        val cancel=MotionEvent.obtain(event);cancel.action=MotionEvent.ACTION_CANCEL
                        super.onTouchEvent(cancel);cancel.recycle()
                        panning=true;scrollTo(scrollX,previous)
                        parent?.requestDisallowInterceptTouchEvent(true)
                    }
                    if(panning){
                        scrollTo(scrollX,(scrollY+lastY-event.y).toInt().coerceIn(0,scrollEnd()))
                        lastY=event.y;return true
                    }
                }
                MotionEvent.ACTION_UP->{
                    velocity?.addMovement(event)
                    if(panning){
                        velocity?.computeCurrentVelocity(1000,touchConfig.scaledMaximumFlingVelocity.toFloat())
                        val speed=-(velocity?.yVelocity ?: 0f)
                        if(kotlin.math.abs(speed)>=touchConfig.scaledMinimumFlingVelocity){
                            kinetic?.fling(0,scrollY,0,speed.toInt(),0,0,0,scrollEnd())
                            flingFrame?.let{host.postOnAnimation(it)}
                        }
                        velocity?.recycle();velocity=null;panning=false;return true
                    }
                    velocity?.recycle();velocity=null
                }
                MotionEvent.ACTION_CANCEL->stopMotion()
            }
        }else if(event.actionMasked==MotionEvent.ACTION_POINTER_DOWN)stopMotion()
        return super.onTouchEvent(event)
    }
    private fun alignConsoleCells(styled:SpannableString,family:String){
        if(!family.equals("monospace",ignoreCase=true))return
        val measured=TextPaint(paint)
        var at=0
        while(at<styled.length){
            val glyph=styled[at]
            if(glyph.code !in 0x2500..0x257f){at++;continue}
            val transition=styled.nextSpanTransition(at,styled.length,StyleSpan::class.java)
            var end=at+1
            while(end<transition&&styled[end]==glyph)end++
            measured.set(paint)
            styled.getSpans(at,at+1,StyleSpan::class.java).forEach{it.updateMeasureState(measured)}
            val cell=measured.measureText("0");val actual=measured.measureText(glyph.toString())
            if(actual>0&&kotlin.math.abs(actual-cell)>.01f)
                styled.setSpan(ScaleXSpan(cell/actual),at,end,33)
            at=end
        }
    }
    private fun report(changed:Boolean,commit:Boolean=false){
        if(!ready||syncing||host.surface==0L||!host.ownsCppField(node,this))return
        val d=resources.displayMetrics.density
        seenRevision=Native.edit(host.surface,node,seenRevision,if(changed)text.toString() else null,
            selectionStart.coerceAtLeast(0),selectionEnd.coerceAtLeast(0),scrollX/d,scrollY/d,
            (layout?.height ?: 0)/d,lineHeight/d,commit)
        host.invalidate()
    }
    fun sync(revision:Long,body:String?,hintText:String,family:String,file:String,runs:IntArray,state:FloatArray){
        syncing=true
        try {
            val d=resources.displayMetrics.density
            val multiline=state[6]!=0f;val readonly=state[7]!=0f
            this.multiline=multiline
            wordWrap=state[13]!=0f
            val key="$hintText|$family|$file|${state[0]}|${state[1]}|${state[6]}|${state[7]}|${state[8]}|${state[10]}|${state[13]}|$d"
            seenRevision=revision
            if(configurationKey!=key){
            if(wasReadOnly!=readonly){
                keyListener=if(readonly)null else editableKeyListener
                setTextIsSelectable(readonly);isCursorVisible=!readonly;wasReadOnly=readonly
            }
            setSingleLine(!multiline);gravity=(if(multiline)Gravity.TOP else Gravity.CENTER_VERTICAL) or Gravity.START
            // Android uses a stable, wide text-layout width in this mode. The
            // View can resize every frame without reshaping unchanged paragraphs.
            setHorizontallyScrolling(!multiline||!wordWrap)
            setPadding((12*d).toInt(),if(multiline)(4*d).toInt() else 0,(12*d).toInt(),if(multiline)(4*d).toInt() else 0)
            setTextSize(TypedValue.COMPLEX_UNIT_PX,state[0]*d)
            typeface=CanvasBackend.typeface(family,file,state[10].toInt(),false)
            setLineSpacing(0f,state[1]);isEnabled=state[8]!=0f;hint=hintText
            configurationKey=key
            }
            if(body!=null){
                preservingViewport=readonly
                val styled=SpannableString(body)
                for(i in runs.indices step 6){
                    val start=runs[i].coerceIn(0,body.length);val end=runs[i+1].coerceIn(start,body.length)
                    if(runs[i+2]!=0)styled.setSpan(ForegroundColorSpan(runs[i+3]),start,end,33)
                    if(runs[i+4]>=600)styled.setSpan(StyleSpan(Typeface.BOLD),start,end,33)
                    if(runs[i+5]!=0)styled.setSpan(UnderlineSpan(),start,end,33)
                }
                // System fallback fonts need not keep box-drawing glyphs in a
                // monospace cell. Preserve Rich's columns without changing text.
                alignConsoleCells(styled,family)
                // Android breaks on LF, but some fonts give the preceding CR
                // a cell of its own. Keep C++/UTF-16 indices and copied CRLF intact.
                for(at in 0 until (styled.length-1).coerceAtLeast(0))
                    if(styled[at]=='\r'&&styled[at+1]=='\n')styled.setSpan(ScaleXSpan(0f),at,at+1,33)
                // Android owns IME composition until committed; C++ echoes of an
                // unchanged string must not replace its Editable/pre-edit spans.
                // For a read-only log, replace the prepared span set atomically.
                // Removing/adding metric spans in its live Editable reflows the
                // whole document once per span, even when the text is identical.
                if(readonly||text.toString()!=body)setText(styled)
                else {
                    val current=text
                    current.getSpans(0,current.length,ForegroundColorSpan::class.java).forEach {current.removeSpan(it)}
                    current.getSpans(0,current.length,StyleSpan::class.java).forEach {current.removeSpan(it)}
                    current.getSpans(0,current.length,UnderlineSpan::class.java).forEach {current.removeSpan(it)}
                    current.getSpans(0,current.length,ScaleXSpan::class.java).forEach {current.removeSpan(it)}
                    for(span in styled.getSpans(0,styled.length,Any::class.java))
                        current.setSpan(span,styled.getSpanStart(span),styled.getSpanEnd(span),33)
                }
            }
            desiredAnchor=state[4].toInt().coerceIn(0,text.length)
            desiredCaret=state[5].toInt().coerceIn(0,text.length)
            desiredScrollX=(state[2]*d).toInt();desiredScrollY=(state[3]*d).toInt();pending=true
            desiredBottom=state[12]!=0f
        } finally {syncing=false}
    }
    fun placed(){
        syncing=true
        try{if(pending){
            if(selectionStart!=desiredAnchor||selectionEnd!=desiredCaret)setSelection(desiredAnchor,desiredCaret)
            // Only the native layout has exact final font/wrapping metrics.
            val end=((layout?.height ?: 0)-height+compoundPaddingTop+compoundPaddingBottom).coerceAtLeast(0)
            scrollTo(desiredScrollX,if(desiredBottom)end else desiredScrollY);pending=false
        }}finally{syncing=false}
        // Report shaping metrics without requesting another frame recursively.
        if(host.surface!=0L&&host.ownsCppField(node,this)){
            val d=resources.displayMetrics.density
            seenRevision=Native.edit(host.surface,node,seenRevision,null,selectionStart.coerceAtLeast(0),selectionEnd.coerceAtLeast(0),
                scrollX/d,scrollY/d,(layout?.height ?: 0)/d,lineHeight/d,false)
        }
    }
}
