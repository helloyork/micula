#include <micula/image_view.h>
#include <filesystem>
#include <fstream>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <thread>

using namespace micula;
static void Check(bool ok,const char *message){if(!ok){std::fprintf(stderr,"FAIL: %s\n",message);std::exit(1);}}
int main(int argc, char **argv){
    Check(SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED)),"COM initialization");
    wchar_t directory[MAX_PATH],name[MAX_PATH];
    Check(GetTempPathW(MAX_PATH,directory)&&GetTempFileNameW(directory,L"mic",0,name),"temporary image path");
    const std::wstring path=name;
    auto writeImage = [&](int width, int height) {
        BITMAPFILEHEADER file={};file.bfType=0x4d42;file.bfOffBits=sizeof(file)+sizeof(BITMAPINFOHEADER);
        file.bfSize=file.bfOffBits+width*height*4;
        BITMAPINFOHEADER info={};info.biSize=sizeof(info);info.biWidth=width;info.biHeight=height;
        info.biPlanes=1;info.biBitCount=32;info.biCompression=BI_RGB;
        {std::ofstream stream(std::filesystem::path(path),std::ios::binary);
            const std::vector<unsigned> pixels(width*height,0xffff0000u);
            stream.write(reinterpret_cast<const char *>(&file),sizeof(file));
            stream.write(reinterpret_cast<const char *>(&info),sizeof(info));
            stream.write(reinterpret_cast<const char *>(pixels.data()),pixels.size()*4);
            Check(bool(stream),"write image fixture");}
    };
    writeImage(64, 32);
    {
        std::ifstream stream(std::filesystem::path(path), std::ios::binary | std::ios::ate);
        Check(bool(stream) && stream.tellg() > 0, "open memory decode fixture");
        std::vector<std::byte> encoded(static_cast<std::size_t>(stream.tellg()));
        stream.seekg(0);
        stream.read(reinterpret_cast<char *>(encoded.data()), static_cast<std::streamsize>(encoded.size()));
        Check(bool(stream), "read memory decode fixture");

        const auto fromFile = DecodeImage(path, 24, 8);
        const auto fromMemory = DecodeImageFromMemory(encoded.data(), encoded.size(), 24, 8);
        Check(fromFile && fromMemory && fromMemory->width == 16 && fromMemory->height == 8 &&
              fromMemory->bytes == fromFile->bytes, "decode std::byte buffer with size limits");
        Check(!DecodeImageFromMemory(nullptr, encoded.size()) &&
              !DecodeImageFromMemory(encoded.data(), 0) &&
              !DecodeImageFromMemory(encoded.data(), 1), "reject invalid encoded data");
    }
    const auto embedded = DecodeImageResource(nullptr, 101);
    Check(embedded && embedded->width == 1 && embedded->height == 1 &&
          embedded->bytes == std::vector<BYTE>{0, 0, 128, 128},
          "decode embedded PNG to premultiplied BGRA");
    Check(!DecodeImageResource(nullptr, 102) && !DecodeImageResource(nullptr, 0x10065),
          "reject missing and out-of-range resource IDs");
    {
        struct TestWindow : Window {
            const wchar_t *Title() const override { return L"Image preload test"; }
            const wchar_t *ClassName() const override { return L"MiculaImagePreloadTest"; }
        } window;
        Check(!window.PrepareImage(path) && window.LastImageResult()==E_PENDING,
              "prepare requires a window");
        Check(window.Create(100,100,false,nullptr),"create preload window");
        if (!window.dc)
            Check(!window.Image(path,0) && window.LastImageResult()==E_PENDING,
                  "normal lookup before context creation");
        auto *prepared=window.PrepareImage(path);
        Check(prepared && window.Image(path,0)==prepared,"preload warms the normal lookup");
        Check(window.LastImageResult()==S_OK,"successful image result");

        Check(window.Image(embedded) != nullptr, "upload decoded resource pixels");

        auto invalid=std::make_shared<ImagePixels>();
        const auto cached=window.images.size();
        Check(!window.Image(invalid) && window.LastImageResult()==E_INVALIDARG &&
              window.images.size()==cached,"invalid pixels do not poison the cache");

        if (argc > 1) {
            window.SetImageCacheLimit(1024);
            auto loadBatch = [&](bool inFrame) {
                unsigned loaded=0, failed=0;
                for (const auto &file : std::filesystem::directory_iterator(argv[1])) {
                    if (file.path().extension()!=L".png") continue;
                    if (auto *bitmap=window.PrepareImage(file.path().wstring(),80,80)) {
                        ++loaded;
                        if (inFrame) window.dc->DrawBitmap(bitmap);
                    }
                    else {
                        ++failed;
                        std::fwprintf(stderr,L"%ls: 0x%08lx\n",file.path().c_str(),
                                      static_cast<unsigned long>(window.LastImageResult()));
                    }
                }
                std::printf("%s: %u succeeded, %u failed\n",inFrame ? "In-frame PNG loads" : "PNG preloads",loaded,failed);
                Check(loaded && !failed,"bulk PNG preloads");
            };
            loadBatch(false);
            window.ReleaseImages();
            window.dc->BeginDraw();
            loadBatch(true);
            Check(SUCCEEDED(window.dc->EndDraw()),"draw all PNGs in one frame");
        }
        DestroyWindow(window.hwnd);
    }
    {
        Surface owner;
        Check(!owner.Image(path,0),"image without a drawing context must not load");
        const auto &graphics=Device();Check(graphics.Ready(),"graphics device");
        Check(SUCCEEDED(graphics.d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&owner.dc)),"offscreen context");
        auto *full=owner.Image(path,0);auto *half=owner.Image(path,32);auto *thumbnail=owner.Image(path,16);
        Check(full&&half&&thumbnail,"decode image at three widths");
        Check(full->GetPixelSize().width==64&&full->GetPixelSize().height==32,"full resolution");
        Check(half->GetPixelSize().width==32&&half->GetPixelSize().height==16,"half resolution");
        Check(thumbnail->GetPixelSize().width==16&&thumbnail->GetPixelSize().height==8,"thumbnail resolution");
        Check(owner.Image(path,32)==half,"reuse matching decode width");
        const auto props=D2D1::BitmapProperties1(D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM,D2D1_ALPHA_MODE_PREMULTIPLIED));
        ID2D1Bitmap1 *target=nullptr;
        Check(SUCCEEDED(owner.dc->CreateBitmap(D2D1::SizeU(100,100),nullptr,0,&props,&target)),"offscreen target");
        owner.dc->SetTarget(target);
        ImageView image(path,100,100,32);image.host=&owner;image.rect=Rect(0,0,100,100);
        const auto wanted=image.Measure(Room{});Check(wanted.w.size==100&&wanted.h.size==100,"fixed image dimensions");
        Painter painter;painter.rt=owner.dc;
        owner.dc->BeginDraw();owner.dc->Clear(D2D1::ColorF(0,0,0,0));image.Paint(painter);
        Check(SUCCEEDED(owner.dc->EndDraw()),"paint image");
        auto readProps=props;readProps.bitmapOptions=D2D1_BITMAP_OPTIONS_CPU_READ|D2D1_BITMAP_OPTIONS_CANNOT_DRAW;
        ID2D1Bitmap1 *readback=nullptr;
        Check(SUCCEEDED(owner.dc->CreateBitmap(D2D1::SizeU(100,100),nullptr,0,&readProps,&readback)),"readback bitmap");
        Check(SUCCEEDED(readback->CopyFromBitmap(nullptr,target,nullptr)),"readback copy");
        D2D1_MAPPED_RECT mapped={};Check(SUCCEEDED(readback->Map(D2D1_MAP_OPTIONS_READ,&mapped)),"readback map");
        Check(mapped.bits[5*mapped.pitch+50*4+3]==0,"aspect-fit letterbox remains transparent");
        Check(mapped.bits[50*mapped.pitch+50*4+2]>240&&mapped.bits[50*mapped.pitch+50*4+3]>240,"image centered in destination");
        readback->Unmap();readback->Release();
        image.SetSource(path+L".missing");owner.dc->BeginDraw();image.Paint(painter);
        Check(SUCCEEDED(owner.dc->EndDraw()),"missing image is harmless");
        owner.SetImageCacheLimit(2);
        Check(owner.images.size()==2,"trim existing cache");
        for (UINT width = 1; width <= 8; ++width) {
            Check(owner.Image(path,width)!=nullptr,"decode under cache limit");
            Check(!owner.Image(path+std::to_wstring(width),0),"cache failed decode");
            Check(owner.images.size()==2,"successes and failures share cache limit");
        }

        writeImage(8, 256);
        Check(owner.Image(path,8)->GetPixelSize().height==4,"cached old file");
        owner.InvalidateImage(path);
        auto *tall=owner.Image(path,8,64);
        Check(tall&&tall->GetPixelSize().width==2&&tall->GetPixelSize().height==64,
              "invalidate replaced file and limit tall image by height");
        const auto missing=path+L".retry";
        Check(!owner.Image(missing,8,64),"initially missing file");
        Check(CopyFileW(path.c_str(),missing.c_str(),FALSE),"create previously missing file");
        owner.InvalidateImage(missing);
        Check(owner.Image(missing,8,64)!=nullptr,"retry failed decode after invalidation");
        DeleteFileW(missing.c_str());

        std::shared_ptr<const ImagePixels> pixels;
        std::thread worker([&] {
            const HRESULT hr=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
            Check(SUCCEEDED(hr),"worker COM initialization");
            pixels=DecodeImage(path,8,64);
            CoUninitialize();
        });
        worker.join();
        Check(pixels&&pixels->width==2&&pixels->height==64,"worker decode without a surface");
        image.SetPixels(pixels);
        Check(owner.Image(pixels)!=nullptr,"upload worker pixels");
        owner.dc->SetTarget(nullptr);target->Release();owner.ReleaseDevice();
        Check(owner.images.empty(),"image resources released");
        Check(DeleteFileW(path.c_str()),"remove source before device recreation");
        Check(SUCCEEDED(graphics.d2dDevice->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE,&owner.dc)),
              "recreate offscreen context");
        auto *restored=owner.Image(pixels);
        Check(restored&&restored->GetPixelSize().height==64,"restore from pixels after device release");
        owner.ReleaseDevice();
    }
    DeleteFileW(path.c_str());CoUninitialize();
    std::puts("PASS: image decoding, per-width cache, aspect-fit pixels, source changes and cleanup");
}
