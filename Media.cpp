#define NOMINMAX
#include "Media.h"
#include <thread>
#include <memory>
#include <d3d11.h>
#include <windows.data.pdf.interop.h>
#pragma comment(lib,"windows.data.pdf.lib")
#pragma comment(lib,"d3d11.lib")
#pragma comment(lib,"delayimp.lib")
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.Storage.Streams.h>
#include <winrt/Windows.ApplicationModel.DataTransfer.h>
#include <winrt/Windows.Data.Pdf.h>
#include <winrt/Windows.Graphics.Imaging.h>
#pragma comment(lib,"windowsapp.lib")

using namespace winrt;
using namespace Windows::Storage;
using namespace Windows::Storage::Streams;
using namespace Windows::Graphics::Imaging;
using namespace Windows::ApplicationModel::DataTransfer;

static void readTexts(MediaResult& result) {
    result.historyEnabled=Clipboard::IsHistoryEnabled();
    if (!result.historyEnabled) return;
    auto history=Clipboard::GetHistoryItemsAsync().get();
    if (history.Status()!=ClipboardHistoryItemsResultStatus::Success) return;
    for (auto item:history.Items()) {
        auto content=item.Content();
        if (!content.Contains(StandardDataFormats::Text())) continue;
        try {
            auto text=content.GetTextAsync().get();
            if (!text.empty()) result.texts.emplace_back(text.c_str());
        } catch (const hresult_error&) { /* A clipboard entry may have expired. */ }
    }
}

// A software surface keeps short-lived preview windows independent of GPU drivers.
static HBITMAP pdfPreview(const IRandomAccessStream& stream) {
    auto document=Windows::Data::Pdf::PdfDocument::LoadFromStreamAsync(stream).get();
    auto page=document.GetPage(0);
    auto size=page.Size();
    float scale=1100.f/std::max(size.Width,size.Height);
    UINT w=std::max(1u,UINT(size.Width*scale)),h=std::max(1u,UINT(size.Height*scale));
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    check_hresult(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr,0,D3D11_SDK_VERSION,device.put(),nullptr,context.put()));
    com_ptr<IPdfRendererNative> renderer;
    check_hresult(PdfCreateRenderer(device.as<IDXGIDevice>().get(),renderer.put()));
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width=w;
    desc.Height=h;
    desc.MipLevels=desc.ArraySize=desc.SampleDesc.Count=1;
    desc.Format=DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    com_ptr<ID3D11Texture2D> target,readback;
    check_hresult(device->CreateTexture2D(&desc,nullptr,target.put()));
    auto params=PdfRenderParams({},w,h);
    check_hresult(renderer->RenderPageToSurface(page.as<IUnknown>().get(),target.as<IDXGISurface>().get(),{},&params));
    page.Close();
    desc.BindFlags=0;
    desc.Usage=D3D11_USAGE_STAGING;
    desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    check_hresult(device->CreateTexture2D(&desc,nullptr,readback.put()));
    context->CopyResource(readback.get(),target.get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    check_hresult(context->Map(readback.get(),0,D3D11_MAP_READ,0,&mapped));
    BITMAPINFO info{};
    info.bmiHeader={sizeof(BITMAPINFOHEADER),LONG(w),-LONG(h),1,32,BI_RGB};
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (bitmap) for (UINT y=0;y<h;++y)
        memcpy(static_cast<BYTE*>(bits)+y*w*4,static_cast<BYTE*>(mapped.pData)+y*mapped.RowPitch,w*4);
    context->Unmap(readback.get(),0);
    return bitmap;
}

static HBITMAP thumbnail(const std::wstring& path) {
    auto file=StorageFile::GetFileFromPathAsync(path).get();
    IRandomAccessStream stream=file.OpenAsync(FileAccessMode::Read).get();
    if (_wcsicmp(file.FileType().c_str(),L".pdf")==0) return pdfPreview(stream);
    auto decoder=BitmapDecoder::CreateAsync(stream).get();
    unsigned w=decoder.PixelWidth(), h=decoder.PixelHeight();
    if (!w || !h) return nullptr;
    double factor=std::min(1.0,1200.0/std::max(w,h));
    BitmapTransform transform;
    transform.ScaledWidth(std::max(1u,unsigned(w*factor)));
    transform.ScaledHeight(std::max(1u,unsigned(h*factor)));
    auto pixels=decoder.GetPixelDataAsync(BitmapPixelFormat::Bgra8,BitmapAlphaMode::Straight,
        transform,ExifOrientationMode::RespectExifOrientation,ColorManagementMode::DoNotColorManage).get().DetachPixelData();
    w=transform.ScaledWidth();
    h=transform.ScaledHeight();
    if (decoder.OrientedPixelWidth()!=decoder.PixelWidth()) std::swap(w,h);
    if (pixels.size()!=w*h*4) return nullptr;
    BITMAPINFO info{};
    auto& header=info.bmiHeader;
    header.biSize=sizeof(header);
    header.biWidth=w;
    header.biHeight=-LONG(h);
    header.biPlanes=1;
    header.biBitCount=32;
    void* bits=nullptr;
    auto bitmap=CreateDIBSection(nullptr,&info,DIB_RGB_COLORS,&bits,nullptr,0);
    if (!bitmap) return nullptr;
    for (unsigned i=0;i<pixels.size();i+=4) {
        int alpha=pixels[i+3];
        for (unsigned j=0;j<3;++j)
            pixels[i+j]=static_cast<BYTE>((pixels[i+j]*alpha+51*(255-alpha))/255);
    }
    memcpy(bits,pixels.data(),pixels.size());
    return bitmap;
}

void loadMedia(HWND window, unsigned version, std::wstring path) {
    std::thread([window,version,path=std::move(path)] {
        auto result=std::make_unique<MediaResult>();
        result->version=version;
        result->clipboard=path.empty();
        bool initialized=false;
        try {
            init_apartment(apartment_type::multi_threaded);
            initialized=true;
            if (result->clipboard) readTexts(*result);
            else result->image=thumbnail(path);
        } catch (const hresult_error&) { /* The panel displays an unavailable state. */ }
        if (initialized) {
            clear_factory_cache();
            uninit_apartment();
        }
        if (PostMessageW(window,mediaReady,0,reinterpret_cast<LPARAM>(result.get()))) result.release();
    }).detach();
}
