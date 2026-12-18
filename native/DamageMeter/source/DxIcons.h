// 读 PNG（WIC，最大 4096）并录制上传到 DX12 纹理。调用方负责提交命令表、等待后释放上传缓冲。
#pragma once
#include <windows.h>
#include <d3d12.h>
#include <wincodec.h>
#include <cstring>
#include <vector>

namespace dm {
inline bool ReadPngRgba(const wchar_t* path,std::vector<unsigned char>& rgba,UINT& width,UINT& height) {
    const HRESULT apartment=CoInitializeEx(nullptr,COINIT_MULTITHREADED);
    IWICImagingFactory* factory=nullptr; IWICBitmapDecoder* decoder=nullptr;
    IWICBitmapFrameDecode* frame=nullptr; IWICFormatConverter* converter=nullptr;
    bool ok=false;
    if(SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory,nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&factory))) &&
       SUCCEEDED(factory->CreateDecoderFromFilename(path,nullptr,GENERIC_READ,WICDecodeMetadataCacheOnLoad,&decoder)) &&
       SUCCEEDED(decoder->GetFrame(0,&frame)) && SUCCEEDED(frame->GetSize(&width,&height)) &&
       width>0 && height>0 && width<=4096 && height<=4096 &&
       SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
       SUCCEEDED(converter->Initialize(frame,GUID_WICPixelFormat32bppRGBA,WICBitmapDitherTypeNone,nullptr,0,WICBitmapPaletteTypeCustom))) {
        rgba.resize(size_t(width)*height*4);
        ok=SUCCEEDED(converter->CopyPixels(nullptr,width*4,UINT(rgba.size()),rgba.data()));
    }
    if(converter) converter->Release();
    if(frame) frame->Release();
    if(decoder) decoder->Release();
    if(factory) factory->Release();
    if(SUCCEEDED(apartment)) CoUninitialize();
    return ok;
}

inline bool RecordRgbaTexture(ID3D12Device* device,ID3D12GraphicsCommandList* list,const unsigned char* pixels,UINT width,UINT height,
                              D3D12_CPU_DESCRIPTOR_HANDLE srv,ID3D12Resource** texture,ID3D12Resource** upload) {
    *texture=nullptr; *upload=nullptr;
    if(!pixels || !width || !height || width>4096 || height>4096) return false;
    D3D12_HEAP_PROPERTIES gpuHeap{}; gpuHeap.Type=D3D12_HEAP_TYPE_DEFAULT;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D; desc.Width=width; desc.Height=height;
    desc.DepthOrArraySize=1; desc.MipLevels=1; desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM; desc.SampleDesc.Count=1;
    if(FAILED(device->CreateCommittedResource(&gpuHeap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(texture)))) return false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{}; UINT64 bytes=0;
    device->GetCopyableFootprints(&desc,0,1,0,&footprint,nullptr,nullptr,&bytes);
    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER; bufferDesc.Width=bytes; bufferDesc.Height=1;
    bufferDesc.DepthOrArraySize=1; bufferDesc.MipLevels=1; bufferDesc.SampleDesc.Count=1; bufferDesc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES cpuHeap{}; cpuHeap.Type=D3D12_HEAP_TYPE_UPLOAD;
    if(FAILED(device->CreateCommittedResource(&cpuHeap,D3D12_HEAP_FLAG_NONE,&bufferDesc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(upload)))) {
        (*texture)->Release(); *texture=nullptr; return false;
    }
    void* mapped=nullptr; const D3D12_RANGE none{0,0};
    if(FAILED((*upload)->Map(0,&none,&mapped))) { (*upload)->Release(); (*texture)->Release(); *upload=*texture=nullptr; return false; }
    for(UINT y=0;y<height;++y)
        memcpy(static_cast<unsigned char*>(mapped)+footprint.Offset+size_t(y)*footprint.Footprint.RowPitch,pixels+size_t(y)*width*4,size_t(width)*4);
    (*upload)->Unmap(0,nullptr);
    D3D12_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format=DXGI_FORMAT_R8G8B8A8_UNORM; view.ViewDimension=D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping=D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING; view.Texture2D.MipLevels=1;
    device->CreateShaderResourceView(*texture,&view,srv);
    D3D12_TEXTURE_COPY_LOCATION src{}; src.pResource=*upload; src.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT; src.PlacedFootprint=footprint;
    D3D12_TEXTURE_COPY_LOCATION dst{}; dst.pResource=*texture; dst.Type=D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION; barrier.Transition.pResource=*texture;
    barrier.Transition.Subresource=D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore=D3D12_RESOURCE_STATE_COPY_DEST; barrier.Transition.StateAfter=D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    list->ResourceBarrier(1,&barrier);
    return true;
}
inline bool RecordPngTexture(ID3D12Device* device,ID3D12GraphicsCommandList* list,const wchar_t* path,
                             D3D12_CPU_DESCRIPTOR_HANDLE srv,ID3D12Resource** texture,ID3D12Resource** upload) {
    std::vector<unsigned char> pixels; UINT width=0,height=0;
    if(!ReadPngRgba(path,pixels,width,height)) { *texture=nullptr; *upload=nullptr; return false; }
    return RecordRgbaTexture(device,list,pixels.data(),width,height,srv,texture,upload);
}

}
