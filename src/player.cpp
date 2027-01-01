// Backdrop player: shows one video or picture behind the desktop icons, then ends. One process per wallpaper per screen, so a
// broken video never takes down the one that is showing, and ending it gives every byte back.
//
//   player.exe <parent window> <x,y,w,h> <window to report to> <id>
//
// Settings arrive on standard input as "name<TAB>value" lines, before "go" and at any time after it. If the pipe
// closes, the controller is gone and the player ends too.
#include "common.h"
#include "gpu.h"
#include <dcomp.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mfmediaengine.h>
#include <mftransform.h>
#include <mferror.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <endpointvolume.h>
#include <psapi.h>
#include <wincodec.h>
#include <wrl/implements.h>
#include <deque>
#include <mutex>
#include <thread>
#include <stdio.h>
#include "picture_vs.h"
#include "picture_ps.h"

namespace {

HWND g_wnd, g_report;
WORD g_id;
int g_w, g_h;
DWORD g_mainThread;
HANDLE g_wake;                                   // set when there is a new line to act on
std::mutex g_lock;
std::vector<std::pair<std::string, std::string>> g_lines;

void Tell(PlayerEvent e, LPARAM v) { if (g_report) PostMessage(g_report, WM_BD_PLAYER, MAKEWPARAM(e, g_id), v); }
void Push(std::string k, std::string v) { { std::lock_guard g(g_lock); g_lines.emplace_back(std::move(k), std::move(v)); } SetEvent(g_wake); }
LONGLONG Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
const double kTick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / (double)f.QuadPart; }();   // seconds per tick

struct Failed { HRESULT hr; };                   // this file can't be played
struct Lost { HRESULT hr; };                     // the graphics chip went away
void Need(HRESULT hr) { if (FAILED(hr)) throw Failed{hr}; }
void NeedGpu(HRESULT hr) { if (FAILED(hr)) throw Lost{hr}; }

/* ---------- colour steps, written the way the interface writes them: "saturate(1.45) contrast(1.08)", "warm" ---------- */
struct Step { float m[12]; };
std::vector<Step> ParseLook(const std::string& s) {
  std::vector<Step> out; size_t i = 0;
  while (i < s.size() && out.size() < 8) {
    while (i < s.size() && s[i] == ' ') i++;
    size_t a = i; while (i < s.size() && s[i] != '(' && s[i] != ' ') i++;
    std::string n = s.substr(a, i - a); float v = 1;
    if (i < s.size() && s[i] == '(') { v = (float)atof(s.c_str() + i + 1); i = s.find(')', i); if (i == std::string::npos) break; i++; }
    if (n.empty()) break;
    auto add = [&](std::initializer_list<float> m) { Step t{}; std::copy(m.begin(), m.end(), t.m); out.push_back(t); };
    if (n == "brightness") add({v, 0, 0, 0, 0, v, 0, 0, 0, 0, v, 0});
    else if (n == "contrast") { float o = (1 - v) / 2; add({v, 0, 0, o, 0, v, 0, o, 0, 0, v, o}); }
    else if (n == "saturate" || n == "grayscale") {
      float q = n == "saturate" ? v : 1 - std::min(v, 1.f), r = .2126f, g = .7152f, b = .0722f;
      add({r + (1 - r) * q, g - g * q, b - b * q, 0, r - r * q, g + (1 - g) * q, b - b * q, 0, r - r * q, g - g * q, b + (1 - b) * q, 0});
    } else if (n == "sepia") {
      float q = 1 - std::min(v, 1.f);
      add({.393f + .607f * q, .769f - .769f * q, .189f - .189f * q, 0, .349f - .349f * q, .686f + .314f * q, .168f - .168f * q, 0, .272f - .272f * q, .534f - .534f * q, .131f + .869f * q, 0});
    } else if (n == "hue-rotate") {
      float c = cosf(v * 3.14159265f / 180), k = sinf(v * 3.14159265f / 180);
      add({.213f + c * .787f - k * .213f, .715f - c * .715f - k * .715f, .072f - c * .072f + k * .928f, 0,
           .213f - c * .213f + k * .143f, .715f + c * .285f + k * .140f, .072f - c * .072f - k * .283f, 0,
           .213f - c * .213f - k * .787f, .715f - c * .715f + k * .715f, .072f + c * .928f + k * .072f, 0});
    } else if (n == "warm") add({1.1f, .05f, 0, .02f, 0, 1, 0, .005f, 0, 0, .78f, 0});
    else if (n == "cool") add({.84f, 0, 0, 0, 0, .97f, .03f, 0, 0, .06f, 1.1f, .03f});
    else if (n == "night") add({.5f, .05f, 0, 0, 0, .55f, .05f, .005f, 0, .08f, .78f, .03f});
    else for (auto& [name, steps] : {std::pair{"vivid", "saturate(1.45) contrast(1.08)"}, {"soft", "contrast(.86) brightness(1.07) saturate(.9)"}, {"faded", "sepia(.4) contrast(.88) brightness(1.06)"}, {"mono", "grayscale(1)"}})
      if (n == name) for (auto& t : ParseLook(steps)) out.push_back(t);
  }
  if (out.size() > 8) out.resize(8);
  return out;
}

/* ---------- sound: only exists while something should be heard, so it never keeps the PC awake ---------- */
class Sound {
  struct Notify : Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IMFMediaEngineNotify> {
    std::mutex m; ComPtr<IMFMediaEngine> e; double at = 0;
    STDMETHODIMP EventNotify(DWORD ev, DWORD_PTR, DWORD) override {
      if (ev != MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA) return S_OK;               // a file with no sound just stays silent
      ComPtr<IMFMediaEngine> now; { std::lock_guard g(m); now = e; }
      if (now) { now->SetCurrentTime(at); now->Play(); }                         // not while holding the lock: these call straight back in here
      return S_OK;
    }
  };
  ComPtr<Notify> n_;
public:
  bool On() const { return !!n_; }
  void Start(const std::wstring& file, double at, double speed, double vol) {
    Stop();
    ComPtr<IMFMediaEngineClassFactory> f; if (FAILED(CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&f)))) return;
    auto n = Microsoft::WRL::Make<Notify>(); n->at = at;
    ComPtr<IMFAttributes> a; if (FAILED(MFCreateAttributes(&a, 1))) return; a->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, n.Get());
    ComPtr<IMFMediaEngine> e; if (FAILED(f->CreateInstance(MF_MEDIA_ENGINE_AUDIOONLY, a.Get(), &e))) return;
    { std::lock_guard g(n->m); n->e = e; } n_ = n;
    e->SetLoop(TRUE); e->SetVolume(vol); e->SetDefaultPlaybackRate(speed); e->SetPlaybackRate(speed);
    BSTR s = SysAllocString(file.c_str()); e->SetSource(s); SysFreeString(s);
  }
  void Volume(double v) { if (n_) n_->e->SetVolume(v); }
  void Speed(double v) { if (n_) { n_->e->SetDefaultPlaybackRate(v); n_->e->SetPlaybackRate(v); } }
  void Stop() { if (!n_) return; ComPtr<IMFMediaEngine> e; { std::lock_guard g(n_->m); e.Swap(n_->e); } if (e) e->Shutdown(); n_.Reset(); }
};

/* ---------- is another program playing sound? looked at twice a second, and only while the wallpaper has sound ---------- */
class Others {
  HANDLE stop_ = nullptr; std::thread t_;
  static bool Heard() {
    ComPtr<IMMDeviceEnumerator> en; ComPtr<IMMDevice> d; ComPtr<IAudioSessionManager2> m; ComPtr<IAudioSessionEnumerator> all; int n = 0;
    if (FAILED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&en))) || FAILED(en->GetDefaultAudioEndpoint(eRender, eMultimedia, &d)) || FAILED(d->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)m.GetAddressOf())) || FAILED(m->GetSessionEnumerator(&all)) || FAILED(all->GetCount(&n))) return false;
    for (int i = 0; i < n; i++) {
      ComPtr<IAudioSessionControl> c; ComPtr<IAudioSessionControl2> c2; ComPtr<IAudioMeterInformation> meter; DWORD pid = 0; float peak = 0; if (FAILED(all->GetSession(i, &c)) || FAILED(c.As(&c2)) || c2->IsSystemSoundsSession() == S_OK || FAILED(c2->GetProcessId(&pid)) || pid == GetCurrentProcessId()) continue;
      if (FAILED(c.As(&meter)) || FAILED(meter->GetPeakValue(&peak)) || peak < .002f) continue;
      wchar_t name[MAX_PATH]{}; DWORD k = MAX_PATH; if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { QueryFullProcessImageName(p, 0, name, &k); CloseHandle(p); } if (wcsstr(name, L"Backdrop Player")) continue;        // the one on the other screen
      return true;
    }
    return false;
  }
public:
  ~Others() { Stop(); }
  void Start() {
    if (stop_) return; stop_ = CreateEvent(nullptr, TRUE, FALSE, nullptr);
    t_ = std::thread([e = stop_] { HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED); (void)hr; int run = 0; bool on = false;
      while (WaitForSingleObject(e, 500) == WAIT_TIMEOUT) { bool h = Heard(); if (h == on) { run = 0; continue; } if (++run < (h ? 2 : 6)) continue; on = h; run = 0; Push("others", h ? "1" : "0"); }        // a second of real sound before going quiet, three of silence before coming back
      CoUninitialize(); });
  }
  void Stop() { if (!stop_) return; SetEvent(stop_); if (t_.joinable()) t_.join(); CloseHandle(stop_); stop_ = nullptr; }
};

/* ---------- the video: read, decoded by the graphics chip, a few frames ahead ---------- */
struct Frame { ComPtr<IMFSample> sample; double media = 0, due = 0, len = 0; };   // seconds: in the file, and on our endless timeline

class Player {
  ComPtr<ID3D11Device> dev_; ComPtr<ID3D11DeviceContext> ctx_; ComPtr<IMFDXGIDeviceManager> mgr_;
  ComPtr<IDXGISwapChain1> chain_; ComPtr<IDCompositionDesktopDevice> dc_; ComPtr<IDCompositionTarget> target_; ComPtr<IDCompositionVisual2> vis_;
  ComPtr<ID3D11VertexShader> vs_; ComPtr<ID3D11PixelShader> ps_; ComPtr<ID3D11SamplerState> samp_; ComPtr<ID3D11Buffer> cb_;
  ComPtr<IMFSourceReader> rd_;
  ComPtr<ID3D11Texture2D> own_;                  // used when the decoder's own surfaces can't be drawn from
  struct View { ID3D11Texture2D* tex; UINT slice; ComPtr<ID3D11ShaderResourceView> y, c; }; std::vector<View> views_;
  UINT codedW_ = 0, codedH_ = 0, showW_ = 0, showH_ = 0, showX_ = 0, showY_ = 0, rot_ = 0; double par_ = 1, fps_ = 30; bool ten_ = false; float yuv_[12]{};
  std::deque<Frame> ahead_; Frame cur_; size_t want_ = 4;
  double base_ = 0, first_ = -1, end_ = 0, skipTo_ = -1; int passFrames_ = 0; bool still_ = false;
  LONGLONG t0_ = 0; double paused_at_ = 0; bool running_ = false, shown_ = false; LONGLONG fadeEnd_ = 0;
  HANDLE timer_ = nullptr; Sound sound_; Others others_; bool quiet_ = false, hush_ = false;       // hush_: another program is playing sound
  ComPtr<ID3D11ShaderResourceView> photo_;       // a still picture instead of a video
  // settings
  std::wstring file_; std::vector<Step> look_; std::string fit_ = "fill", enter_ = "fade"; double zoom_ = 1, x_ = .5, y_ = .5, speed_ = 1, vol_ = 0, at_ = 0; int enterMs_ = 350; bool flip_ = false, go_ = false, wantPause_ = false;
  // numbers for the measurements
  UINT64 drawn_ = 0, dropped_ = 0, loops_ = 0; LONGLONG last_ = 0, began_ = Now(); double maxGap_ = 0, sumGap_ = 0; UINT64 gaps_ = 0; double firstMs_ = 0; bool direct_ = false, hard_ = false;

public:
  int Run() {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); (void)com; Need(MFStartup(MF_VERSION, MFSTARTUP_LITE));
    timer_ = CreateWaitableTimerEx(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    Gpu();
    while (!go_) { WaitForSingleObject(g_wake, INFINITE); if (!Lines()) return PX_OK; }
    Open();
    for (;;) {
      if (!Lines()) break;
      if (fadeEnd_ && Now() >= fadeEnd_) { fadeEnd_ = 0; Settle(); }
      if (shown_ && (wantPause_ || still_)) { if (running_) Pause(); Wait(fadeEnd_ ? (fadeEnd_ - Now()) * kTick : -1); continue; }
      if (!Fill()) continue;
      if (!shown_) { if (!photo_) Next(); Draw(); Show(); if (!wantPause_) Resume(); continue; }
      if (!running_) Resume();
      double now = Clock(), wait = (ahead_.front().due - now) / speed_;
      if (wait > .0005) { if (fadeEnd_) wait = std::min(wait, std::max(.001, (fadeEnd_ - Now()) * kTick)); if (Wait(wait)) continue; now = Clock(); if (ahead_.front().due - now > .0005) continue; }
      if (now - ahead_.front().due > .5) t0_ += (LONGLONG)((now - ahead_.front().due) / speed_ / kTick);        // the PC was busy or asleep: carry on from here
      while (ahead_.size() > 1 && ahead_[1].due <= now) { ahead_.pop_front(); dropped_++; }
      Next(); Draw();
      LONGLONG t = Now(); if (last_) { double g = (t - last_) * kTick; maxGap_ = std::max(maxGap_, g); sumGap_ += g; gaps_++; } last_ = t;
    }
    others_.Stop(); sound_.Stop(); return PX_OK;
  }

private:
  double Clock() { return (Now() - t0_) * kTick * speed_; }
  void Resume() { t0_ = Now() - (LONGLONG)(paused_at_ / speed_ / kTick); running_ = true; last_ = 0; Hear(); }
  void Pause() { paused_at_ = Clock(); running_ = false; last_ = 0; sound_.Stop(); others_.Stop(); hush_ = false; }
  void Hear() {
    if (vol_ > 0 && running_ && !photo_ && quiet_) others_.Start(); else { others_.Stop(); hush_ = false; }
    if (vol_ > 0 && running_ && !photo_ && !hush_) { if (sound_.On()) sound_.Volume(vol_); else sound_.Start(file_, cur_.media, speed_, vol_); } else sound_.Stop();
  }

  // true if a new line arrived before the time was up
  bool Wait(double seconds) {
    if (seconds < 0) { WaitForSingleObject(g_wake, INFINITE); return true; }
    LARGE_INTEGER d; d.QuadPart = -(LONGLONG)(seconds * 1e7); if (d.QuadPart > -1) return false;
    SetWaitableTimer(timer_, &d, 0, nullptr, nullptr, FALSE); HANDLE h[2]{g_wake, timer_};
    return WaitForMultipleObjects(2, h, FALSE, INFINITE) == WAIT_OBJECT_0;
  }

  bool Lines() {                                 // false: time to end
    std::vector<std::pair<std::string, std::string>> in; { std::lock_guard g(g_lock); if (g_lines.empty()) return true; in.swap(g_lines); }
    bool redraw = false;
    for (auto& [k, v] : in) {
      double n = atof(v.c_str()); redraw |= k == "fit" || k == "zoom" || k == "x" || k == "y" || k == "flip" || k == "look";
      if (k == "quit") return false;
      else if (k == "open") file_ = Widen(v);
      else if (k == "go") go_ = true;
      else if (k == "at") at_ = n / 1000;
      else if (k == "enter") { char kind[16]{}; int ms = 350; sscanf_s(v.c_str(), "%15s %d", kind, (unsigned)sizeof kind, &ms); enter_ = kind; enterMs_ = std::clamp(ms, 0, 5000); }
      else if (k == "fit") fit_ = v;
      else if (k == "zoom") zoom_ = std::clamp(n, 10., 1000.) / 100;
      else if (k == "x") x_ = std::clamp(n, 0., 100.) / 100;
      else if (k == "y") y_ = std::clamp(n, 0., 100.) / 100;
      else if (k == "flip") flip_ = n != 0;
      else if (k == "look") look_ = ParseLook(v);
      else if (k == "speed") { double s = std::clamp(n, 10., 400.) / 100; if (running_) { double c = Clock(); speed_ = s; t0_ = Now() - (LONGLONG)(c / s / kTick); } else speed_ = s; sound_.Speed(s); }
      else if (k == "vol") { vol_ = std::clamp(n, 0., 100.) / 100; Hear(); }
      else if (k == "quiet") { quiet_ = n != 0; Hear(); }
      else if (k == "others") { hush_ = n != 0 && quiet_; Hear(); }
      else if (k == "where") Tell(PE_AT, (LPARAM)(cur_.media * 1000));
      else if (k == "pause") wantPause_ = true;
      else if (k == "play") wantPause_ = false;
      else if (k == "still") Still((HANDLE)_strtoui64(v.c_str(), nullptr, 10), PE_STILL);
      else if (k == "shot") Still((HANDLE)_strtoui64(v.c_str(), nullptr, 10), PE_SHOT);
      else if (k == "stats") Stats();
      else if (k == "clear") { drawn_ = dropped_ = loops_ = gaps_ = 0; maxGap_ = sumGap_ = 0; last_ = 0; }
    }
    if (redraw && shown_ && (cur_.sample || photo_)) Draw();
    return true;
  }

  void Gpu() {
    ComPtr<IDXGIFactory2> f; NeedGpu(MakeDevice(MonitorFromWindow(g_wnd, MONITOR_DEFAULTTONEAREST), -4, &dev_, &ctx_, &f)); ComPtr<IDXGIDevice1> dx; dev_.As(&dx);
    UINT token; NeedGpu(MFCreateDXGIDeviceManager(&token, &mgr_)); NeedGpu(mgr_->ResetDevice(dev_.Get(), token));

    DXGI_SWAP_CHAIN_DESC1 d{}; d.Width = g_w; d.Height = g_h; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    d.BufferCount = 2; d.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD; d.AlphaMode = DXGI_ALPHA_MODE_IGNORE; d.Scaling = DXGI_SCALING_STRETCH;
    NeedGpu(f->CreateSwapChainForComposition(dev_.Get(), &d, nullptr, &chain_));
    NeedGpu(DCompositionCreateDevice2(dx.Get(), IID_PPV_ARGS(&dc_))); NeedGpu(dc_->CreateTargetForHwnd(g_wnd, TRUE, &target_));
    NeedGpu(dc_->CreateVisual(&vis_)); NeedGpu(vis_->SetContent(chain_.Get()));

    NeedGpu(dev_->CreateVertexShader(k_vs, sizeof k_vs, nullptr, &vs_)); NeedGpu(dev_->CreatePixelShader(k_ps, sizeof k_ps, nullptr, &ps_));
    D3D11_SAMPLER_DESC s{}; s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; s.MaxLOD = D3D11_FLOAT32_MAX; NeedGpu(dev_->CreateSamplerState(&s, &samp_));
    D3D11_BUFFER_DESC b{sizeof(Constants), D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER}; NeedGpu(dev_->CreateBuffer(&b, nullptr, &cb_));
  }

  /* ---- reading ---- */
  HRESULT Ask(REFGUID format) { ComPtr<IMFMediaType> t; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, format); return rd_->SetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, t.Get()); }
  void Photo() {                                 // a picture file: read once, kept on the graphics chip with its smaller versions, so shrinking it stays smooth
    ComPtr<IWICImagingFactory> f; ComPtr<IWICBitmapDecoder> d; ComPtr<IWICBitmapFrameDecode> fr; ComPtr<IWICFormatConverter> c; UINT w = 0, h = 0; Need(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)));
    Need(f->CreateDecoderFromFilename(file_.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)); Need(d->GetFrame(0, &fr)); Need(fr->GetSize(&w, &h)); ComPtr<IWICBitmapSource> src = fr; double k = std::max(w, h) / 8192.;
    if (k > 1) { ComPtr<IWICBitmapScaler> s; Need(f->CreateBitmapScaler(&s)); w = std::max(1u, (UINT)(w / k)); h = std::max(1u, (UINT)(h / k)); Need(s->Initialize(src.Get(), w, h, WICBitmapInterpolationModeFant)); src = s; }
    Need(f->CreateFormatConverter(&c)); Need(c->Initialize(src.Get(), GUID_WICPixelFormat32bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)); std::vector<BYTE> px((size_t)w * h * 4); Need(c->CopyPixels(nullptr, w * 4, (UINT)px.size(), px.data()));
    D3D11_TEXTURE2D_DESC t{}; t.Width = w; t.Height = h; t.ArraySize = 1; t.Format = DXGI_FORMAT_B8G8R8X8_UNORM; t.SampleDesc.Count = 1; t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; t.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ComPtr<ID3D11Texture2D> tex; NeedGpu(dev_->CreateTexture2D(&t, nullptr, &tex)); ctx_->UpdateSubresource(tex.Get(), 0, nullptr, px.data(), w * 4, 0); NeedGpu(dev_->CreateShaderResourceView(tex.Get(), nullptr, &photo_)); ctx_->GenerateMips(photo_.Get()); showW_ = texW_ = w; showH_ = texH_ = h; still_ = true;
  }
  void Open() {
    if (IsPicture(file_)) return Photo();
    ComPtr<IMFByteStream> bytes; Need(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, file_.c_str(), &bytes));
    auto make = [&](bool convert) {
      ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 5); a->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, mgr_.Get()); a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
      a->SetUINT32(MF_SOURCE_READER_D3D11_BIND_FLAGS, D3D11_BIND_DECODER | D3D11_BIND_SHADER_RESOURCE);
      if (convert) a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
      Need(bytes->SetCurrentPosition(0)); Need(MFCreateSourceReaderFromByteStream(bytes.Get(), a.Get(), rd_.ReleaseAndGetAddressOf()));
      Need(rd_->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE)); Need(rd_->SetStreamSelection((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, TRUE));
    };
    make(false); HRESULT hr = Ask(MFVideoFormat_NV12); if (FAILED(hr)) hr = Ask(MFVideoFormat_P010);
    if (FAILED(hr)) { make(true); Need(Ask(MFVideoFormat_NV12)); }        // an unusual format: let Windows convert it
    Shape();
    want_ = (size_t)std::clamp(std::ceil(fps_ * .1), 3., 6.);             // about a tenth of a second ahead, which also hides the join of the loop
    ComPtr<IMFTransform> dec; ComPtr<IMFAttributes> oa;
    if (SUCCEEDED(rd_->GetServiceForStream((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, GUID_NULL, IID_PPV_ARGS(&dec))) && SUCCEEDED(dec->GetOutputStreamAttributes(0, &oa))) {
      oa->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_DECODER | D3D11_BIND_SHADER_RESOURCE); oa->SetUINT32(MF_SA_MINIMUM_OUTPUT_SAMPLE_COUNT, (UINT32)want_ + 2);
    }
    PROPVARIANT len; PropVariantInit(&len); if (at_ > 0 && SUCCEEDED(rd_->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &len)) && len.vt == VT_UI8 && len.uhVal.QuadPart > 0) at_ = fmod(at_, len.uhVal.QuadPart / 1e7);       // past the end: that much into the next round
    if (at_ > .02) { Seek(at_); skipTo_ = at_; }
  }
  void Seek(double t) { PROPVARIANT p; PropVariantInit(&p); p.vt = VT_I8; p.hVal.QuadPart = (LONGLONG)(t * 1e7); Need(rd_->SetCurrentPosition(GUID_NULL, p)); }
  void Shape() {
    ComPtr<IMFMediaType> t; Need(rd_->GetCurrentMediaType((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &t));
    GUID sub{}; t->GetGUID(MF_MT_SUBTYPE, &sub); ten_ = sub == MFVideoFormat_P010; UINT32 a = 0, b = 0;
    Need(MFGetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, &codedW_, &codedH_)); showW_ = codedW_; showH_ = codedH_; showX_ = showY_ = 0;
    MFVideoArea v; if (SUCCEEDED(t->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&v, sizeof v, nullptr)) && v.Area.cx > 0 && v.Area.cy > 0) { showW_ = v.Area.cx; showH_ = v.Area.cy; showX_ = v.OffsetX.value; showY_ = v.OffsetY.value; }
    par_ = SUCCEEDED(MFGetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, &a, &b)) && a && b ? (double)a / b : 1;
    fps_ = SUCCEEDED(MFGetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, &a, &b)) && a && b ? std::clamp((double)a / b, 1., 240.) : 30;
    rot_ = MFGetAttributeUINT32(t.Get(), MF_MT_VIDEO_ROTATION, 0) % 360;
    UINT32 mx = MFGetAttributeUINT32(t.Get(), MF_MT_YUV_MATRIX, 0); bool full = MFGetAttributeUINT32(t.Get(), MF_MT_VIDEO_NOMINAL_RANGE, 0) == MFNominalRange_0_255;
    double kr = .2126, kb = .0722; if (mx == MFVideoTransferMatrix_BT601 || (!mx && showH_ <= 576)) kr = .299, kb = .114; else if (mx == MFVideoTransferMatrix_BT2020_10 || mx == MFVideoTransferMatrix_BT2020_12) kr = .2627, kb = .0593;
    // codes as the shader reads them (0..1); 10-bit video sits in the top bits of 16
    double top = ten_ ? 1023 * 64 / 65535. : 1, lo = full ? 0 : ten_ ? 64 / 1023. : 16 / 255., ys = full ? 1 : ten_ ? 1023 / 876. : 255 / 219., cs = full ? 1 : ten_ ? 1023 / 896. : 255 / 224., mid = ten_ ? 512 / 1023. : 128 / 255., kg = 1 - kr - kb;
    double rv = 2 * (1 - kr) * cs, bu = 2 * (1 - kb) * cs, gu = -bu * kb / kg, gv = -rv * kr / kg;
    double m[12]{ys, 0, rv, -ys * lo - rv * mid, ys, gu, gv, -ys * lo - (gu + gv) * mid, ys, bu, 0, -ys * lo - bu * mid};
    for (int i = 0; i < 12; i++) yuv_[i] = (float)(i % 4 == 3 ? m[i] : m[i] / top);
    views_.clear(); own_.Reset();
  }
  bool Fill() {                                  // keeps a few frames ready; false: look at the lines again first
    if (photo_) return true;
    while (ahead_.size() < want_) {
      if (still_ && !ahead_.empty()) return true;
      DWORD flags = 0; LONGLONG ts = 0; ComPtr<IMFSample> s;
      HRESULT hr = rd_->ReadSample((DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, 0, nullptr, &flags, &ts, &s);
      if (FAILED(hr)) { HRESULT gone = dev_->GetDeviceRemovedReason(); if (FAILED(gone)) throw Lost{gone}; throw Failed{hr}; }
      if (flags & MF_SOURCE_READERF_ERROR) throw Failed{MF_E_INVALIDMEDIATYPE};
      if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) Shape();
      if (s) {
        double m = ts / 1e7; LONGLONG d = 0; if (FAILED(s->GetSampleDuration(&d)) || d <= 0) d = (LONGLONG)(1e7 / fps_);
        passFrames_++;
        if (skipTo_ >= 0 && m + d / 1e7 <= skipTo_ + .001) continue;        // decoding up to where it left off
        skipTo_ = -1; if (first_ < 0) first_ = m;
        Frame f; f.sample = s; f.media = m; f.len = d / 1e7; f.due = base_ + m - first_; end_ = m + f.len; ahead_.push_back(std::move(f));
      }
      if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
        if (!passFrames_) throw Failed{MF_E_INVALID_STREAM_DATA};
        if (first_ >= 0) { base_ += end_ - first_; loops_++; }
        if (passFrames_ == 1 && !ahead_.empty()) { still_ = true; return true; }                               // a "video" of one picture: nothing left to play
        first_ = -1; passFrames_ = 0; skipTo_ = -1; Seek(0);
      }
      if (shown_ && running_ && !ahead_.empty() && ahead_.front().due - Clock() < .004) return true;             // the next picture is due: show it, then read on
      if (WaitForSingleObject(g_wake, 0) == WAIT_OBJECT_0 && shown_) return false;
    }
    return true;
  }
  void Next() { cur_ = std::move(ahead_.front()); ahead_.pop_front(); }

  /* ---- drawing ---- */
  struct Constants { float place[4], turn[4], area[4], edge[4], yuv[12], look[96], info[4]; };
  void Views(ID3D11ShaderResourceView** out) {
    ComPtr<IMFMediaBuffer> buf; Need(cur_.sample->GetBufferByIndex(0, &buf)); ComPtr<IMFDXGIBuffer> gpu; ComPtr<ID3D11Texture2D> tex; UINT slice = 0; D3D11_TEXTURE2D_DESC d{};
    if (SUCCEEDED(buf.As(&gpu))) { hard_ = true; Need(gpu->GetResource(IID_PPV_ARGS(&tex))); gpu->GetSubresourceIndex(&slice); tex->GetDesc(&d); }
    direct_ = tex && (d.BindFlags & D3D11_BIND_SHADER_RESOURCE);
    if (!direct_) {                              // decoded by the processor, or into surfaces that can't be drawn from: copy first
      if (!tex) { d = {}; d.Width = codedW_; d.Height = codedH_; d.Format = ten_ ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12; }
      if (!own_) { D3D11_TEXTURE2D_DESC n{}; n.Width = (d.Width + 1) & ~1u; n.Height = (d.Height + 1) & ~1u; n.MipLevels = n.ArraySize = 1; n.Format = d.Format; n.SampleDesc.Count = 1; n.BindFlags = D3D11_BIND_SHADER_RESOURCE; NeedGpu(dev_->CreateTexture2D(&n, nullptr, &own_)); views_.clear(); }
      if (tex) ctx_->CopySubresourceRegion(own_.Get(), 0, 0, 0, 0, tex.Get(), slice, nullptr);
      else { ComPtr<IMF2DBuffer> two; if (SUCCEEDED(buf.As(&two))) { BYTE* p; LONG pitch; Need(two->Lock2D(&p, &pitch)); ctx_->UpdateSubresource(own_.Get(), 0, nullptr, p, pitch, 0); two->Unlock2D(); }
        else { BYTE* p; DWORD len; Need(buf->Lock(&p, nullptr, &len)); ctx_->UpdateSubresource(own_.Get(), 0, nullptr, p, codedW_ * (ten_ ? 2 : 1), 0); buf->Unlock(); } }
      tex = own_; slice = 0;
    }
    auto it = std::find_if(views_.begin(), views_.end(), [&](const View& v) { return v.tex == tex.Get() && v.slice == slice; });
    if (it == views_.end()) {
      if (views_.size() > 64) views_.clear();
      View v{tex.Get(), slice}; D3D11_SHADER_RESOURCE_VIEW_DESC s{}; s.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; s.Texture2DArray.MipLevels = 1; s.Texture2DArray.FirstArraySlice = slice; s.Texture2DArray.ArraySize = 1;
      s.Format = ten_ ? DXGI_FORMAT_R16_UNORM : DXGI_FORMAT_R8_UNORM; NeedGpu(dev_->CreateShaderResourceView(tex.Get(), &s, &v.y));
      s.Format = ten_ ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R8G8_UNORM; NeedGpu(dev_->CreateShaderResourceView(tex.Get(), &s, &v.c));
      views_.push_back(std::move(v)); it = views_.end() - 1;
    }
    tex->GetDesc(&d); texW_ = d.Width; texH_ = d.Height; out[0] = it->y.Get(); out[1] = it->c.Get();
  }
  UINT texW_ = 1, texH_ = 1;
  void Paint(ID3D11Texture2D* to) {
    ID3D11ShaderResourceView* v[3]{nullptr, nullptr, photo_.Get()}; if (!photo_) Views(v); Constants k{};
    bool side = rot_ == 90 || rot_ == 270; double vw = (side ? showH_ : showW_ * par_), vh = (side ? showW_ * par_ : showH_), r = vw / vh, W = g_w, H = g_h;
    bool big = fit_ != "all", wide = r > W / H; double pw = fit_ == "stretch" ? W : wide == big ? H * r : W, ph = fit_ == "stretch" ? H : wide == big ? H : W / r;
    pw *= zoom_; ph *= zoom_; double left = (W - pw) * x_, top = (H - ph) * y_;
    k.place[0] = (float)((flip_ ? -1 : 1) / pw); k.place[2] = (float)((flip_ ? W - left : -left) / pw); k.place[1] = (float)(1 / ph); k.place[3] = (float)(-top / ph);
    float c = rot_ == 0 ? 1.f : rot_ == 180 ? -1.f : 0.f, s = rot_ == 90 ? 1.f : rot_ == 270 ? -1.f : 0.f; k.turn[0] = c; k.turn[1] = s; k.turn[2] = -s; k.turn[3] = c;
    k.area[0] = (float)showW_ / texW_; k.area[1] = (float)showH_ / texH_; k.area[2] = (float)showX_ / texW_; k.area[3] = (float)showY_ / texH_;
    k.edge[0] = (showX_ + 1.f) / texW_; k.edge[1] = (showY_ + 1.f) / texH_; k.edge[2] = (showX_ + showW_ - 1.f) / texW_; k.edge[3] = (showY_ + showH_ - 1.f) / texH_;
    memcpy(k.yuv, yuv_, sizeof yuv_); for (size_t i = 0; i < look_.size(); i++) memcpy(k.look + i * 12, look_[i].m, sizeof(Step));
    k.info[0] = (float)look_.size(); k.info[1] = .5f / texW_;                // video chroma sits on the left luma column, a quarter chroma sample over
    if (photo_) { k.info[2] = 1; k.info[3] = (float)std::max(0., std::log2(std::max(showW_ / pw, showH_ / ph)) - .25); }
    ctx_->UpdateSubresource(cb_.Get(), 0, nullptr, &k, 0, 0);
    ComPtr<ID3D11RenderTargetView> rtv; NeedGpu(dev_->CreateRenderTargetView(to, nullptr, &rtv));
    D3D11_VIEWPORT vp{0, 0, (float)g_w, (float)g_h, 0, 1}; ctx_->RSSetViewports(1, &vp); ctx_->OMSetRenderTargets(1, rtv.GetAddressOf(), nullptr); ctx_->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    ctx_->VSSetShader(vs_.Get(), nullptr, 0); ctx_->PSSetShader(ps_.Get(), nullptr, 0); ctx_->PSSetSamplers(0, 1, samp_.GetAddressOf()); ctx_->PSSetConstantBuffers(0, 1, cb_.GetAddressOf()); ctx_->PSSetShaderResources(0, 3, v);
    ctx_->Draw(3, 0);
    ID3D11ShaderResourceView* none[3]{}; ctx_->PSSetShaderResources(0, 3, none); ID3D11RenderTargetView* no = nullptr; ctx_->OMSetRenderTargets(1, &no, nullptr);
  }
  void Draw() {
    ComPtr<ID3D11Texture2D> back; NeedGpu(chain_->GetBuffer(0, IID_PPV_ARGS(&back))); Paint(back.Get());
    HRESULT hr = chain_->Present(0, 0); if (hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET) throw Lost{hr}; drawn_++;
  }

  /* ---- arriving: the picture is ready before anything changes on screen, and Windows does the movement ---- */
  void Show() {
    BOOL calm = TRUE; SystemParametersInfo(SPI_GETCLIENTAREAANIMATION, 0, &calm, 0);       // "Animation effects" off in Windows: a plain fade at most
    if (!calm && enter_ == "slide") enter_ = "fade";
    ComPtr<IDCompositionVisual3> v; vis_.As(&v); ComPtr<IDCompositionAnimation> an; double d = enterMs_ / 1000.;
    if (enterMs_ > 0 && enter_ != "none" && v && SUCCEEDED(dc_->CreateAnimation(&an))) {
      if (enter_ == "slide") { an->AddCubic(0, (float)g_w, (float)(-3 * g_w / d), (float)(3 * g_w / d / d), (float)(-g_w / d / d / d)); an->End(d, 0); vis_->SetOffsetX(an.Get()); }
      else { an->AddCubic(0, 0, 0, (float)(3 / d / d), (float)(-2 / d / d / d)); an->End(d, 1); v->SetOpacity(an.Get()); }
      fadeEnd_ = Now() + (LONGLONG)((d + .05) / kTick);
    } else enterMs_ = 0;
    ShowWindow(g_wnd, SW_SHOWNA); NeedGpu(target_->SetRoot(vis_.Get())); NeedGpu(dc_->Commit()); shown_ = true; paused_at_ = cur_.due;
    firstMs_ = (Now() - began_) * kTick * 1000; Tell(PE_SHOWN, enterMs_); BeGentle();
  }
  void Settle() { ComPtr<IDCompositionVisual3> v; vis_.As(&v); if (v) v->SetOpacity(1.f); vis_->SetOffsetX(0.f); dc_->Commit(); }

  /* ---- the still picture that stays on the desktop after this process has gone ---- */
  void Still(HANDLE section, PlayerEvent said) {
    if (cur_.sample || photo_) {
      D3D11_TEXTURE2D_DESC d{}; d.Width = g_w; d.Height = g_h; d.MipLevels = d.ArraySize = 1; d.Format = DXGI_FORMAT_B8G8R8A8_UNORM; d.SampleDesc.Count = 1; d.BindFlags = D3D11_BIND_RENDER_TARGET; ComPtr<ID3D11Texture2D> pic, cpu; NeedGpu(dev_->CreateTexture2D(&d, nullptr, &pic));
      Paint(pic.Get()); d.BindFlags = 0; d.Usage = D3D11_USAGE_STAGING; d.CPUAccessFlags = D3D11_CPU_ACCESS_READ; NeedGpu(dev_->CreateTexture2D(&d, nullptr, &cpu)); ctx_->CopyResource(cpu.Get(), pic.Get());
      D3D11_MAPPED_SUBRESOURCE m; NeedGpu(ctx_->Map(cpu.Get(), 0, D3D11_MAP_READ, 0, &m));
      if (BYTE* p = (BYTE*)MapViewOfFile(section, FILE_MAP_WRITE, 0, 0, (SIZE_T)g_w * g_h * 4)) { for (int y = 0; y < g_h; y++) memcpy(p + (size_t)y * g_w * 4, (BYTE*)m.pData + (size_t)y * m.RowPitch, (size_t)g_w * 4); UnmapViewOfFile(p); }
      ctx_->Unmap(cpu.Get(), 0);
    }
    CloseHandle(section); Tell(said, (LPARAM)(cur_.media * 1000));
  }
  void Stats() {
    PROCESS_MEMORY_COUNTERS_EX m{}; m.cb = sizeof m; GetProcessMemoryInfo(GetCurrentProcess(), (PROCESS_MEMORY_COUNTERS*)&m, sizeof m);
    printf("stats drawn=%llu dropped=%llu loops=%llu avg_gap_ms=%.2f max_gap_ms=%.2f first_ms=%.0f private_mb=%.1f size=%ux%u fps=%.3f hardware=%d direct=%d media_ms=%.0f sound=%d\n", drawn_, dropped_, loops_, gaps_ ? sumGap_ / gaps_ * 1000 : 0, maxGap_ * 1000, firstMs_, m.PrivateUsage / 1048576., showW_, showH_, fps_, hard_, direct_, cur_.media * 1000, sound_.On()); fflush(stdout);
  }
};

void ReadLines() {
  HANDLE in = GetStdHandle(STD_INPUT_HANDLE); std::string rest; char buf[2048]; DWORD n;
  while (ReadFile(in, buf, sizeof buf, &n, nullptr) && n) {
    rest.append(buf, n); size_t e;
    while ((e = rest.find('\n')) != std::string::npos) {
      std::string l = rest.substr(0, e); rest.erase(0, e + 1); if (!l.empty() && l.back() == '\r') l.pop_back();
      size_t t = l.find('\t'); if (!l.empty()) Push(l.substr(0, t), t == std::string::npos ? "" : l.substr(t + 1));
    }
  }
  Push("quit", "");                              // the controller has gone
}

int g_code = PX_OK;
LRESULT CALLBACK Proc(HWND h, UINT m, WPARAM w, LPARAM l) {
  if (m == WM_NCHITTEST) return HTTRANSPARENT;
  if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
  if (m == WM_DESTROY) { g_code = PX_NO_WINDOW; PostQuitMessage(0); return 0; }       // Explorer restarted and took the desktop with it
  return DefWindowProc(h, m, w, l);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);                     // someone is waiting for the first picture; from then on it is gentle
  if (__argc < 5) return PX_USAGE;
  HWND parent = (HWND)_wcstoui64(__wargv[1], nullptr, 10); int x = 0, y = 0; if (swscanf_s(__wargv[2], L"%d,%d,%d,%d", &x, &y, &g_w, &g_h) != 4 || g_w < 1 || g_h < 1) return PX_USAGE;
  g_report = (HWND)_wcstoui64(__wargv[3], nullptr, 10); g_id = (WORD)_wtoi(__wargv[4]); g_wake = CreateEvent(nullptr, FALSE, FALSE, nullptr); g_mainThread = GetCurrentThreadId();

  WNDCLASS wc{}; wc.lpfnWndProc = Proc; wc.hInstance = inst; wc.lpszClassName = L"BackdropPicture"; RegisterClass(&wc);
  // This thread only looks after the window: it shares its input queue with Explorer's desktop, so it must never be busy.
  g_wnd = CreateWindowEx(WS_EX_NOREDIRECTIONBITMAP | WS_EX_NOACTIVATE | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOPARENTNOTIFY, L"BackdropPicture", L"", WS_CHILD | WS_DISABLED, x, y, g_w, g_h, parent, nullptr, inst, nullptr);
  if (!g_wnd) return PX_NO_WINDOW;
  SetLayeredWindowAttributes(g_wnd, 0, 255, LWA_ALPHA); SetWindowPos(g_wnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE); Tell(PE_WINDOW, (LPARAM)g_wnd);

  std::thread(ReadLines).detach();
  std::thread work([] {
    int code;
    try { Player p; code = p.Run(); }
    catch (const Failed& f) { printf("failed %08lX\n", f.hr); fflush(stdout); Tell(PE_FAILED, (LPARAM)(DWORD)f.hr); code = PX_BAD_FILE; }
    catch (const Lost& f) { printf("lost %08lX\n", f.hr); fflush(stdout); code = PX_DEVICE_LOST; }
    if (g_code == PX_OK) g_code = code; PostThreadMessage(g_mainThread, WM_QUIT, 0, 0);
  });
  MSG m; while (GetMessage(&m, nullptr, 0, 0) > 0) DispatchMessage(&m);
  if (g_code == PX_NO_WINDOW) Push("quit", "");
  WaitForSingleObject(work.native_handle(), 1500);                       // let the graphics driver and any sound close properly, but never hang
  TerminateProcess(GetCurrentProcess(), (UINT)g_code); return g_code;
}
