// Backdrop copier: makes the lighter copy of a video, and the small pictures the library shows. One job, then it ends.
//
//   copier.exe copy <video> <copy.mp4> <screen w> <screen h> <most frames a second> <window to report to> <number>
//   copier.exe stills <window to report to>      reads "number<TAB>video or picture<TAB>picture.jpg" lines
//   copier.exe record ...                        films a scene or web wallpaper: see record.h
//   copier.exe paint ... / unpaint ...           Windows' colour and lock screen: see paint.h
//
// A copy covers the screen exactly, keeps the whole picture (so it can still be moved left and right) and its sound, and
// is written by the graphics chip. A video that is already light enough is left alone (exit code PX_ENOUGH).
#include "common.h"
#include "gpu.h"
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <mferror.h>
#include <codecapi.h>
#include <wincodec.h>
#include <windows.graphics.capture.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <mmdeviceapi.h>
#include <audiopolicy.h>
#include <wrl/wrappers/corewrappers.h>
#include <wrl/implements.h>
#include <wrl/event.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <winioctl.h>
#include <emmintrin.h>
#include <windows.system.userprofile.h>
#include <shcore.h>
#include <shlwapi.h>
#include <array>
#include "record_vs.h"
#include "record_y.h"
#include "record_uv.h"
#include "record_mixy.h"
#include "record_mixuv.h"
#include "record_small.h"
#include <stdio.h>
#include <atomic>
#include <thread>

namespace {

struct Failed { HRESULT hr; const char* at; };
#define NEED(x) do { HRESULT hr_ = (x); if (FAILED(hr_)) throw Failed{hr_, #x}; } while (0)
constexpr DWORD kVideo = (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, kAudio = (DWORD)MF_SOURCE_READER_FIRST_AUDIO_STREAM;

LONGLONG LengthOf(IMFSourceReader* r) { PROPVARIANT p; PropVariantInit(&p); LONGLONG n = 0; if (SUCCEEDED(r->GetPresentationAttribute((DWORD)MF_SOURCE_READER_MEDIASOURCE, MF_PD_DURATION, &p)) && p.vt == VT_UI8) n = (LONGLONG)p.uhVal.QuadPart; PropVariantClear(&p); return n; }
LONGLONG SizeOf(const wchar_t* f) { WIN32_FILE_ATTRIBUTE_DATA d; return GetFileAttributesEx(f, GetFileExInfoStandard, &d) ? ((LONGLONG)d.nFileSizeHigh << 32) + d.nFileSizeLow : 0; }

/* ---------- a lighter copy ---------- */
int Copy(const wchar_t* in, const wchar_t* out, UINT screenW, UINT screenH, UINT most, HWND report, WPARAM number) {
  ComPtr<ID3D11Device> dev; ComPtr<IMFDXGIDeviceManager> mgr; UINT token;
  NEED(MakeDevice(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), -7, &dev)); NEED(MFCreateDXGIDeviceManager(&token, &mgr)); NEED(mgr->ResetDevice(dev.Get(), token));

  ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 4); a->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, mgr.Get()); a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE); a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE);
  ComPtr<IMFSourceReader> rd; NEED(MFCreateSourceReaderFromURL(in, a.Get(), &rd));
  NEED(rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE)); NEED(rd->SetStreamSelection(kVideo, TRUE));

  // what is it?
  ComPtr<IMFMediaType> was; NEED(rd->GetNativeMediaType(kVideo, 0, &was)); UINT32 w = 0, h = 0, n = 0, d = 0, pn = 1, pd = 1; NEED(MFGetAttributeSize(was.Get(), MF_MT_FRAME_SIZE, &w, &h));
  double fps = SUCCEEDED(MFGetAttributeRatio(was.Get(), MF_MT_FRAME_RATE, &n, &d)) && n && d ? (double)n / d : 30; if (!n || !d) { n = 30; d = 1; }
  MFVideoArea area; if (SUCCEEDED(was->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&area, sizeof area, nullptr)) && area.Area.cx > 0 && area.Area.cy > 0) { w = area.Area.cx; h = area.Area.cy; }
  if (FAILED(MFGetAttributeRatio(was.Get(), MF_MT_PIXEL_ASPECT_RATIO, &pn, &pd)) || !pn || !pd) pn = pd = 1;
  UINT32 curve = MFGetAttributeUINT32(was.Get(), MF_MT_TRANSFER_FUNCTION, 0), turned = MFGetAttributeUINT32(was.Get(), MF_MT_VIDEO_ROTATION, 0);
  LONGLONG length = LengthOf(rd.Get()); if (length <= 0) return PX_ENOUGH;
  double full = w * (double)pn / pd, scale = std::min(1., std::max(screenW / full, screenH / (double)h)); int keep = std::max(1, (int)std::lround(fps / most - .1));
  UINT cw = ((UINT)std::lround(full * scale) + 1) & ~1u, ch = ((UINT)std::lround(h * scale) + 1) & ~1u; double rate = SizeOf(in) * 8. / (length / 1e7);
  bool hdr = curve == MFVideoTransFunc_2084 || curve == MFVideoTransFunc_HLG;                          // these lose their point in a plain copy
  printf("source %ux%u %.2f fps %.1f Mbit/s %.1f s, copy %ux%u every %d\n", w, h, fps, rate / 1e6, length / 1e7, cw, ch, keep);
  if (hdr || turned || (keep == 1 && cw * (double)ch > .85 * full * h && rate < 25e6)) return PX_ENOUGH;
  double outFps = fps / keep; UINT32 bits = (UINT32)std::clamp(cw * (double)ch * outFps * .085, 3e6, 24e6); bits = (UINT32)std::min<double>(bits, std::max(3e6, rate));       // never more than the original had

  // the chip decodes and shrinks; colours stay as they were written
  ComPtr<IMFMediaType> raw; MFCreateMediaType(&raw); raw->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); raw->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); MFSetAttributeSize(raw.Get(), MF_MT_FRAME_SIZE, cw, ch);
  MFSetAttributeRatio(raw.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1); raw->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); MFSetAttributeRatio(raw.Get(), MF_MT_FRAME_RATE, n, d);
  UINT32 matrix = MFGetAttributeUINT32(was.Get(), MF_MT_YUV_MATRIX, h <= 576 ? MFVideoTransferMatrix_BT601 : MFVideoTransferMatrix_BT709), range = MFGetAttributeUINT32(was.Get(), MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
  auto colours = [&](IMFMediaType* t) { t->SetUINT32(MF_MT_YUV_MATRIX, matrix); t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, range); t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFGetAttributeUINT32(was.Get(), MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709)); t->SetUINT32(MF_MT_TRANSFER_FUNCTION, curve ? curve : (UINT32)MFVideoTransFunc_709); };
  colours(raw.Get()); NEED(rd->SetCurrentMediaType(kVideo, nullptr, raw.Get())); ComPtr<IMFMediaType> got; NEED(rd->GetCurrentMediaType(kVideo, &got));

  std::wstring part = std::wstring(out) + L".part.mp4"; ComPtr<IMFAttributes> wa; MFCreateAttributes(&wa, 4); wa->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, mgr.Get()); wa->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
  ComPtr<IMFSinkWriter> wr; NEED(MFCreateSinkWriterFromURL(part.c_str(), nullptr, wa.Get(), &wr));
  ComPtr<IMFMediaType> hevc; MFCreateMediaType(&hevc); hevc->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); hevc->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_HEVC); MFSetAttributeSize(hevc.Get(), MF_MT_FRAME_SIZE, cw, ch); MFSetAttributeRatio(hevc.Get(), MF_MT_FRAME_RATE, n, d * keep);
  MFSetAttributeRatio(hevc.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1); hevc->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive); hevc->SetUINT32(MF_MT_AVG_BITRATE, bits); colours(hevc.Get());
  DWORD v = 0, s = (DWORD)-1; NEED(wr->AddStream(hevc.Get(), &v)); MFSetAttributeRatio(got.Get(), MF_MT_FRAME_RATE, n, d * keep);
  ComPtr<IMFAttributes> how; MFCreateAttributes(&how, 5); how->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_PeakConstrainedVBR); how->SetUINT32(CODECAPI_AVEncCommonMeanBitRate, bits); how->SetUINT32(CODECAPI_AVEncCommonMaxBitRate, bits * 2); how->SetUINT32(CODECAPI_AVEncMPVGOPSize, (UINT32)std::lround(outFps * 2)); how->SetUINT32(CODECAPI_AVEncCommonQualityVsSpeed, 100);
  if (FAILED(wr->SetInputMediaType(v, got.Get(), how.Get()))) NEED(wr->SetInputMediaType(v, got.Get(), nullptr));

  // sound: as it is when it is AAC, otherwise made into AAC. A video without any stays silent.
  ComPtr<IMFMediaType> at; if (SUCCEEDED(rd->GetNativeMediaType(kAudio, 0, &at)) && SUCCEEDED(rd->SetStreamSelection(kAudio, TRUE))) {
    GUID sub{}; at->GetGUID(MF_MT_SUBTYPE, &sub); bool done = false;
    if (sub == MFAudioFormat_AAC) done = SUCCEEDED(rd->SetCurrentMediaType(kAudio, nullptr, at.Get())) && SUCCEEDED(wr->AddStream(at.Get(), &s)) && SUCCEEDED(wr->SetInputMediaType(s, at.Get(), nullptr));
    else {
      ComPtr<IMFMediaType> pcm, aac; MFCreateMediaType(&pcm); pcm->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); pcm->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM); pcm->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); pcm->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000); pcm->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
      ComPtr<IMFMediaType> now; MFCreateMediaType(&aac); aac->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio); aac->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_AAC); aac->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16); aac->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000); aac->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2); aac->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, 24000);
      done = SUCCEEDED(rd->SetCurrentMediaType(kAudio, nullptr, pcm.Get())) && SUCCEEDED(rd->GetCurrentMediaType(kAudio, &now)) && SUCCEEDED(wr->AddStream(aac.Get(), &s)) && SUCCEEDED(wr->SetInputMediaType(s, now.Get(), nullptr));
    }
    if (!done) throw Failed{MF_E_INVALIDMEDIATYPE, "sound"};
  }
  NEED(wr->BeginWriting());

  LONGLONG end = 0; int i = 0, told = -1; UINT frames = 0; ComPtr<IMFSample> held; LONGLONG heldAt = 0;
  auto put = [&](LONGLONG until) { if (!held) return; held->SetSampleTime(heldAt); held->SetSampleDuration(std::max<LONGLONG>(1, until - heldAt)); NEED(wr->WriteSample(v, held.Get())); held.Reset(); frames++; };
  for (int open = s == (DWORD)-1 ? 1 : 2; open > 0;) {
    DWORD st = 0, flags = 0; LONGLONG ts = 0; ComPtr<IMFSample> x; NEED(rd->ReadSample((DWORD)MF_SOURCE_READER_ANY_STREAM, 0, &st, &flags, &ts, &x)); if (flags & MF_SOURCE_READERF_ERROR) throw Failed{MF_E_INVALID_STREAM_DATA, "read"};
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) open--; if (!x) continue;
    ComPtr<IMFMediaType> kind; GUID major{}; rd->GetCurrentMediaType(st, &kind); kind->GetGUID(MF_MT_MAJOR_TYPE, &major);
    if (major == MFMediaType_Video) {
      LONGLONG len = 0; if (FAILED(x->GetSampleDuration(&len)) || len <= 0) len = (LONGLONG)(1e7 / fps); end = std::max(end, ts + len);
      if (i++ % keep == 0) { put(ts); held = x; heldAt = ts; }                                       // the original's own times, so the copy can take over at the same moment; each picture lasts until the next one that is kept
      int pct = (int)std::clamp<LONGLONG>(ts * 100 / length, 0, 99); if (pct != told && report) { told = pct; PostMessage(report, WM_BD_COPY, number, pct); }
    } else if (s != (DWORD)-1 && ts >= 0) NEED(wr->WriteSample(s, x.Get()));
  }
  put(end); NEED(wr->Finalize()); wr.Reset(); rd.Reset(); if (frames < 2) { DeleteFile(part.c_str()); return PX_ENOUGH; }

  // is it whole? only then does it get its real name
  ComPtr<IMFSourceReader> check; NEED(MFCreateSourceReaderFromURL(part.c_str(), nullptr, &check)); if (std::llabs(LengthOf(check.Get()) - end) > 5000000) throw Failed{MF_E_INVALID_STREAM_DATA, "the copy has another length"}; check.Reset();
  if (!MoveFileEx(part.c_str(), out, MOVEFILE_REPLACE_EXISTING)) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "rename"};
  printf("made %u frames, %.1f MB\n", frames, SizeOf(out) / 1048576.); return PX_OK;
}

/* ---------- small pictures for the library ---------- */
ComPtr<IWICImagingFactory> g_wic;
constexpr UINT kTall = 480;
void SaveJpeg(IWICBitmapSource* from, const wchar_t* out, UINT tall = kTall, float quality = .88f) {
  UINT w = 0, h = 0; NEED(from->GetSize(&w, &h)); if (!w || !h) throw Failed{E_FAIL, "empty"}; UINT nh = std::min(tall, h), nw = std::max(1u, (UINT)std::lround(w * (double)nh / h));
  ComPtr<IWICBitmapSource> sized = from; if (nh != h) { ComPtr<IWICBitmapScaler> sc; NEED(g_wic->CreateBitmapScaler(&sc)); NEED(sc->Initialize(from, nw, nh, WICBitmapInterpolationModeFant)); sized = sc; } ComPtr<IWICFormatConverter> fc; NEED(g_wic->CreateFormatConverter(&fc)); NEED(fc->Initialize(sized.Get(), GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom));
  std::wstring part = std::wstring(out) + L".part"; ComPtr<IWICStream> st; NEED(g_wic->CreateStream(&st)); NEED(st->InitializeFromFilename(part.c_str(), GENERIC_WRITE));
  ComPtr<IWICBitmapEncoder> en; NEED(g_wic->CreateEncoder(GUID_ContainerFormatJpeg, nullptr, &en)); NEED(en->Initialize(st.Get(), WICBitmapEncoderNoCache)); ComPtr<IWICBitmapFrameEncode> f; ComPtr<IPropertyBag2> bag; NEED(en->CreateNewFrame(&f, &bag));
  PROPBAG2 q{}; q.pstrName = (LPOLESTR)L"ImageQuality"; VARIANT v; VariantInit(&v); v.vt = VT_R4; v.fltVal = quality; bag->Write(1, &q, &v); NEED(f->Initialize(bag.Get())); NEED(f->SetSize(nw, nh)); WICPixelFormatGUID pf = GUID_WICPixelFormat24bppBGR; NEED(f->SetPixelFormat(&pf)); NEED(f->WriteSource(fc.Get(), nullptr)); NEED(f->Commit()); NEED(en->Commit());
  f.Reset(); en.Reset(); st.Reset(); if (!MoveFileEx(part.c_str(), out, MOVEFILE_REPLACE_EXISTING)) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "rename"};
}

void OnePicture(const std::wstring& in, const std::wstring& out, IMFDXGIDeviceManager* chip) {      // chip: it decodes and shrinks, so no full-size picture ever sits in memory. Without: the processor does it
  if (IsPicture(in) || in.ends_with(L".gif")) { ComPtr<IWICBitmapDecoder> d; NEED(g_wic->CreateDecoderFromFilename(in.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &d)); ComPtr<IWICBitmapFrameDecode> f; NEED(d->GetFrame(0, &f)); return SaveJpeg(f.Get(), out.c_str()); }
  ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 3); if (chip) { a->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, chip); a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE); a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE); } else a->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  ComPtr<IMFSourceReader> rd; NEED(MFCreateSourceReaderFromURL(in.c_str(), a.Get(), &rd)); NEED(rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE)); NEED(rd->SetStreamSelection(kVideo, TRUE));
  ComPtr<IMFMediaType> was; NEED(rd->GetNativeMediaType(kVideo, 0, &was)); UINT32 turn = MFGetAttributeUINT32(was.Get(), MF_MT_VIDEO_ROTATION, 0) % 360, fw = 0, fh = 0, pn = 1, pd = 1; NEED(MFGetAttributeSize(was.Get(), MF_MT_FRAME_SIZE, &fw, &fh));
  MFVideoArea shown; if (SUCCEEDED(was->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&shown, sizeof shown, nullptr)) && shown.Area.cx > 0 && shown.Area.cy > 0) { fw = shown.Area.cx; fh = shown.Area.cy; } if (FAILED(MFGetAttributeRatio(was.Get(), MF_MT_PIXEL_ASPECT_RATIO, &pn, &pd)) || !pn || !pd) pn = pd = 1;
  ComPtr<IMFMediaType> t; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  if (chip) {                                                                      // twice the size it is kept at: the last step down is done with care. The chip also turns it upright
    double k = std::min(1., kTall * 2. / fh); UINT tw = std::max(2u, ((UINT)std::lround(fw * (double)pn / pd * k) + 1) & ~1u), th = std::max(2u, ((UINT)std::lround(fh * k) + 1) & ~1u); if (turn % 180) std::swap(tw, th); turn = 0;
    MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, tw, th); MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
  }
  NEED(rd->SetCurrentMediaType(kVideo, nullptr, t.Get())); LONGLONG length = LengthOf(rd.Get());
  std::vector<BYTE> best; UINT bw = 0, bh = 0; double bestLight = -1;
  for (double where : {.12, .45, .75}) {                                          // a fade from black makes a poor picture: then look further on
    PROPVARIANT p; PropVariantInit(&p); p.vt = VT_I8; p.hVal.QuadPart = (LONGLONG)(length * where); rd->SetCurrentPosition(GUID_NULL, p);
    ComPtr<IMFSample> s; for (int i = 0; i < 400 && !s; i++) { DWORD flags = 0; if (FAILED(rd->ReadSample(kVideo, 0, nullptr, &flags, nullptr, &s)) || (flags & MF_SOURCE_READERF_ENDOFSTREAM)) break; } if (!s) continue;
    ComPtr<IMFMediaType> now; NEED(rd->GetCurrentMediaType(kVideo, &now)); UINT32 w, h; NEED(MFGetAttributeSize(now.Get(), MF_MT_FRAME_SIZE, &w, &h)); MFVideoArea v; UINT sw = w, sh = h; if (SUCCEEDED(now->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, (UINT8*)&v, sizeof v, nullptr)) && v.Area.cx > 0) { sw = v.Area.cx; sh = v.Area.cy; }
    LONG stride = (LONG)MFGetAttributeUINT32(now.Get(), MF_MT_DEFAULT_STRIDE, w * 4); ComPtr<IMFMediaBuffer> b; NEED(s->ConvertToContiguousBuffer(&b)); BYTE* px; DWORD len; NEED(b->Lock(&px, nullptr, &len)); size_t pitch = (size_t)std::abs(stride); std::vector<BYTE> pic((size_t)sw * sh * 4); double sum = 0;
    if (len >= pitch * h) for (UINT y = 0; y < sh; y++) { BYTE* row = px + pitch * (stride < 0 ? h - 1 - y : y); memcpy(&pic[(size_t)y * sw * 4], row, (size_t)sw * 4); if (y % 16 == 0) for (UINT x = 0; x < sw; x += 16) sum += row[x * 4] + row[x * 4 + 1] * 2 + row[x * 4 + 2]; }
    b->Unlock(); double light = sum / 4 / ((sw / 16 + 1.) * (sh / 16 + 1.)); if (light > bestLight) { bestLight = light; best = std::move(pic); bw = sw; bh = sh; } if (light > 22) break;
  }
  if (best.empty()) throw Failed{MF_E_INVALID_STREAM_DATA, "no picture"}; ComPtr<IWICBitmap> bmp; NEED(g_wic->CreateBitmapFromMemory(bw, bh, GUID_WICPixelFormat32bppBGR, bw * 4, (UINT)best.size(), best.data(), &bmp)); if (!turn) return SaveJpeg(bmp.Get(), out.c_str());
  ComPtr<IWICBitmapFlipRotator> r; NEED(g_wic->CreateBitmapFlipRotator(&r)); NEED(r->Initialize(bmp.Get(), turn == 90 ? WICBitmapTransformRotate90 : turn == 180 ? WICBitmapTransformRotate180 : WICBitmapTransformRotate270)); SaveJpeg(r.Get(), out.c_str());
}
int Stills(HWND report) {                                                          // a few side by side, in the order they were asked for: someone is looking at the window
  NEED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic))); HANDLE in = GetStdHandle(STD_INPUT_HANDLE); std::string all; char buf[4096]; DWORD n; while (ReadFile(in, buf, sizeof buf, &n, nullptr) && n) all.append(buf, n);
  struct Row { int k; std::wstring in, out; }; std::vector<Row> rows;
  for (size_t at = 0, e; (e = all.find('\n', at)) != std::string::npos; at = e + 1) { std::string l = all.substr(at, e - at); if (!l.empty() && l.back() == '\r') l.pop_back(); size_t a = l.find('\t'), b = l.find('\t', a + 1); if (a != std::string::npos && b != std::string::npos) rows.push_back({atoi(l.c_str()), Widen(std::string_view(l).substr(a + 1, b - a - 1)), Widen(std::string_view(l).substr(b + 1))}); }
  ComPtr<ID3D11Device> dev; ComPtr<IMFDXGIDeviceManager> chip; UINT token; if (FAILED(MakeDevice(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), 0, &dev)) || FAILED(MFCreateDXGIDeviceManager(&token, &chip)) || FAILED(chip->ResetDevice(dev.Get(), token))) chip.Reset();
  std::atomic<size_t> next{0}; std::atomic<int> bad{0}; auto work = [&] {
    HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); for (size_t i; (i = next++) < rows.size();) { auto& r = rows[i]; bool ok = true; try { try { OnePicture(r.in, r.out, chip.Get()); } catch (const Failed&) { if (!chip || IsPicture(r.in)) throw; OnePicture(r.in, r.out, nullptr); } } catch (const Failed& f) { ok = false; bad++; printf("%d failed %08lX %s\n", r.k, f.hr, f.at); } catch (const std::bad_alloc&) { ok = false; bad++; }
      if (report) PostMessage(report, WM_BD_STILL, (WPARAM)r.k, ok); } if (SUCCEEDED(com)) CoUninitialize(); };
  std::vector<std::thread> t; for (size_t i = 0, m = std::min<size_t>({rows.size(), 2, std::max(1u, std::thread::hardware_concurrency() / 4)}); i < m; i++) t.emplace_back(work); for (auto& x : t) x.join();
  return bad ? PX_BAD_FILE : PX_OK;
}

#include "record.h"
#include "paint.h"
}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  std::wstring word = __argc > 1 ? __wargv[1] : L""; int code = PX_USAGE; if (word == L"copy") BeGentle(); else if (word == L"record") SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS); SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX); HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED); (void)com; if (FAILED(MFStartup(MF_VERSION, MFSTARTUP_LITE))) return PX_DEVICE_LOST;
  try {
    if (word == L"copy" && __argc >= 9) code = Copy(__wargv[2], __wargv[3], _wtoi(__wargv[4]), _wtoi(__wargv[5]), std::max(1, _wtoi(__wargv[6])), (HWND)_wcstoui64(__wargv[7], nullptr, 10), (WPARAM)_wtoi(__wargv[8]));
    else if (word == L"record" && __argc >= 11) { NEED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic))); code = Record(__wargv[2], __wargv[3], _wtoi(__wargv[4]), _wtoi(__wargv[5]), _wtoi(__wargv[6]), {(HWND)_wcstoui64(__wargv[7], nullptr, 10), (WPARAM)_wtoi(__wargv[8])}, __wargv[9], __wargv[10], __argc > 11 ? TextIn(__wargv[11]) : L"", __argc > 12 ? __wargv[12] : L""); }
    else if (word == L"paint" && __argc >= 6) code = PaintWindows(_wtoi(__wargv[2]), _wtoi(__wargv[3]), __wargv[4], __wargv[5]);
    else if (word == L"unpaint" && __argc >= 4) code = UnpaintWindows(__wargv[2], __wargv[3]);
    else if (word == L"stills") code = Stills(__argc > 2 ? (HWND)_wcstoui64(__wargv[2], nullptr, 10) : nullptr);
  } catch (const Failed& f) { printf("failed %08lX %s\n", f.hr, f.at); code = PX_BAD_FILE; if (word == L"copy" || word == L"record") for (auto* x : {L".part.mp4", L".take.part.mp4"}) DeleteFile((std::wstring(__wargv[3]) + x).c_str()); }
  fflush(stdout); TerminateProcess(GetCurrentProcess(), (UINT)code); return code;
}
