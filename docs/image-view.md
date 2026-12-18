# ImageView and image resources

`ImageView` displays a static bitmap on Windows. Include `<micula/image_view.h>`
or `<micula/micula.h>`.

## File images

Add the image to a layout and change its source with `SetSource`.

```cpp
auto *preview = page->Add(new micula::ImageView(L"preview.png", 240.0f, 135.0f, 512));
preview->SetSource(L"another.png");
```

The width and height are in DIPs. The image fits inside the arranged rectangle
at its original aspect ratio. The optional fourth and fifth arguments limit
decoded width and height in pixels. Zero leaves that axis unconstrained.
A missing or unreadable file leaves the rectangle empty. Animated files display
their first frame.

## Image cache

Each Windows surface holds up to 128 image entries by default, including failed
file loads. `SetImageCacheLimit(n)` adjusts the entry limit (minimum one) and
evicts the least recently used entries first. Use both decode limits to bound
thumbnail dimensions. `InvalidateImage(path)` drops all cached sizes for that
exact path. Call it on the UI thread after replacing a file or to retry a failed
load. A bitmap returned by `Surface::Image` is borrowed until eviction,
invalidation, or device release. `ReleaseImages()` clears the surface cache.

## Background decoding

For a scrolling gallery, create an `ImageView` with an empty path. On a worker
thread with COM initialized, call `DecodeImage(path, maxWidth, maxHeight)`.
Post the resulting `shared_ptr<const ImagePixels>` to the UI thread and pass it
to `view->SetPixels(pixels)`. The application owns scheduling, cancellation,
and checking that the result still matches the current item and file version.
Use `SetPixels(nullptr)` to clear a recycled view while its next request runs.
Applications can also provide their own immutable, tightly packed,
premultiplied BGRA8 pixels. The first paint can still pay for a Direct2D upload.
To upload ahead of paint, call `Surface::Image(pixels)` on the UI thread once
its context exists. The surface cache retains submitted pixels while their
entries are resident. An ImageView also retains its current pixels so it can
re-upload them after device recreation without reading the file again.

## Preparing images before paint

`Surface::Image` requires a drawing context. The context is normally created
lazily on the first paint and remains available between frames until graphics
resources are released. On the UI thread after `Window::Create`, call
`PrepareImage(path, maxWidth, maxHeight)` to initialize the context and warm
the same cache before the first frame. This call decodes and uploads
synchronously. For large batches, decode on workers and spread UI uploads
over multiple batches.

Read `LastImageResult()` immediately after a null result to distinguish an
unavailable context (`E_PENDING`), invalid input (`E_INVALIDARG`), a WIC
decode miss (reported as `WINCODEC_ERR_BADIMAGE`), or the HRESULT returned by
Direct2D bitmap creation. Direct2D upload failures leave the cache untouched
and can be retried without calling `InvalidateImage`.

## Embedded images

Add a Windows resource file to the executable target and give each encoded
image a numeric `RCDATA` ID. For CMake, enable the `RC` language and add
`images.rc` to the executable sources.

```rc
101 RCDATA "assets/preview.png"
```

```cpp
auto *preview = page->Add(new micula::ImageView(L"", 240.0f, 135.0f));
preview->SetPixels(micula::DecodeImageResource(nullptr, 101, 512, 512));
```

A null module selects the main executable. Pass the owning `HMODULE` for a
resource in a DLL. Keep that module loaded through the decode call. The
returned pixels have their own storage and can be reused after the call.

## Encoded images in memory

`DecodeImageFromMemory(data, size, maxWidth, maxHeight)` accepts a complete
encoded image such as a PNG or JPEG. The size is in bytes. Keep the buffer
valid and unchanged for the duration of the call. The decoder borrows the
encoded data during the call and returns owned, premultiplied BGRA8 pixels.
The file, resource, and memory decoders all require COM on the calling thread,
use the first frame, and return an empty pointer if decoding fails.

An application using SharedCppLib2's `resourced` can pass the resource's
`data()` and `size()` directly. For example, after registering the pack:

```cpp
if (const auto bytes = scl2::res::view("images/preview.png")) {
    preview->SetPixels(micula::DecodeImageFromMemory(bytes->data(), bytes->size(),
                                                     512, 512));
}
```

The same call works with an owning `scl2::bytearray` from `scl2::res::get()`.
For background loading, decode on a COM-initialized worker and call
`SetPixels` on the UI thread.
