// The graphics chip that drives a screen, shared by the player and the copier.
#pragma once
#include <d3d11_4.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;

inline HRESULT MakeDevice(HMONITOR screen, int priority, ID3D11Device** out, ID3D11DeviceContext** ctx = nullptr, IDXGIFactory2** factory = nullptr) {
  ComPtr<IDXGIFactory2> f; HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&f)); if (FAILED(hr)) return hr; ComPtr<IDXGIAdapter1> a, pick;
  for (UINT i = 0; !pick && f->EnumAdapters1(i, &a) == S_OK; i++) { ComPtr<IDXGIOutput> o; for (UINT j = 0; a->EnumOutputs(j, o.ReleaseAndGetAddressOf()) == S_OK; j++) { DXGI_OUTPUT_DESC d; o->GetDesc(&d); if (d.Monitor == screen) pick = a; } }
  UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS; ComPtr<ID3D11Device> dev;
  hr = D3D11CreateDevice(pick.Get(), pick ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION, &dev, nullptr, nullptr); if (FAILED(hr)) return hr;
  ComPtr<ID3D11DeviceContext> c; dev->GetImmediateContext(&c); ComPtr<ID3D11Multithread> mt; if (SUCCEEDED(c.As(&mt))) mt->SetMultithreadProtected(TRUE); ComPtr<IDXGIDevice1> dx; if (SUCCEEDED(dev.As(&dx))) dx->SetGPUThreadPriority(priority);
  if (ctx) *ctx = c.Detach(); if (factory) *factory = f.Detach(); *out = dev.Detach(); return S_OK;
}
