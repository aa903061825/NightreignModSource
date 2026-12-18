// Overlay-owned GPU lifecycle only. Never patches game allocation or copy code.
#include "gpu_submission.h"
#include "gpu_removed.inc"
static IDXGISwapChain3* gRenderOwner=nullptr; // identity only; renderer-owned buffers retain storage
static bool gGpuFaultLogged=false;
static unsigned gGpuTraceSubmissions=0;
static HRESULT gGpuFaultCode=S_OK;
static void AutoAbort(const char* why);
static bool SameComObject(IUnknown* a,IUnknown* b){
 if(!a||!b)return false;
 IUnknown* ai=nullptr;IUnknown* bi=nullptr;
 const bool ok=SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(&ai)))&&SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(&bi)))&&ai==bi;
 if(ai)ai->Release();if(bi)bi->Release();return ok;
}
static void GpuFault(const char* step,HRESULT hr){
 gGpuFaultCode=hr;gCoreFailed=true;gUiVisible=false;gSortieFocused=false;
 const HRESULT reason=gDevice?gDevice->GetDeviceRemovedReason():S_OK;
 if(FAILED(reason))abyss_removed::Report(gDevice,step,hr,nullptr,reason);
 if(gGpuFaultLogged)return;gGpuFaultLogged=true;
 AutoAbort("overlay GPU submission stopped"); // releases any synthetic key and restores only owned Abyss changes
 Log("ABYSS_GPU_FAILURE|step=%s|hr=%08X|device_reason=%08X|last_fence=%llu|overlay_stopped_native_input_released",step,(unsigned)hr,(unsigned)reason,gFenceVal);
}
static bool WaitGpu(){
 if(!gFence)return true;
 const auto completed=gFence->GetCompletedValue();
 if(completed==UINT64_MAX){GpuFault("fence-device-removed",DXGI_ERROR_DEVICE_REMOVED);return false;}
 if(!abyss_gpu::Completed(completed,gFenceVal)){
  const HRESULT hr=gFence->SetEventOnCompletion(gFenceVal,gFenceEvent);
  if(FAILED(hr)){GpuFault("fence-event",hr);return false;}
  const DWORD waited=WaitForSingleObject(gFenceEvent,3000);
  if(waited!=WAIT_OBJECT_0){GpuFault("fence-wait",waited==WAIT_FAILED?HRESULT_FROM_WIN32(GetLastError()):HRESULT_FROM_WIN32(WAIT_TIMEOUT));return false;}
  if(!abyss_gpu::Completed(gFence->GetCompletedValue(),gFenceVal)){GpuFault("fence-readback",DXGI_ERROR_DEVICE_REMOVED);return false;}
 }
 if(gDevice){const HRESULT hr=gDevice->GetDeviceRemovedReason();if(FAILED(hr)){GpuFault("device-before-reuse",hr);return false;}}
 return true;
}
static bool QueueDeviceMatches(){
 if(!gQueue||!gDevice)return false;
 ID3D12Device* device=nullptr;const HRESULT hr=gQueue->GetDevice(IID_PPV_ARGS(&device));
 const bool ok=SUCCEEDED(hr)&&SameComObject(device,gDevice);if(device)device->Release();return ok;
}
static bool BufferMatches(IDXGISwapChain3* sc,UINT index,ID3D12Resource* held){
 ID3D12Resource* current=nullptr;const HRESULT hr=sc->GetBuffer(index,IID_PPV_ARGS(&current));
 const bool ok=SUCCEEDED(hr)&&SameComObject(current,held);if(current)current->Release();return ok;
}

static bool OwnsSwapchain(IUnknown* object){
 if(!object||!gRenderOwner)return false;
 IDXGISwapChain3* canonical=nullptr;const HRESULT hr=object->QueryInterface(IID_PPV_ARGS(&canonical));
 const bool own=SUCCEEDED(hr)&&canonical==gRenderOwner;if(canonical)canonical->Release();return own;
}
