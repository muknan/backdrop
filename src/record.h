// Recordings: a scene or web wallpaper is drawn live by Wallpaper Engine. It is shown once in a window nobody sees, filmed by
// Windows, and cut where it repeats (or blended where it nearly does), so from then on it plays like any video.
//
//   copier.exe record <project.json> <recording.mp4> <w> <h> <frames a second> <window to report to> <number> <Wallpaper Engine's folder> <working folder> <options.txt or -> [<library picture.jpg>]
//
// Wallpaper Engine runs from the working folder: a copy of its program and links to its own folders, with settings of its
// own. So his installation and his settings are never touched. It is muted from its first moment and ends with the recording.
#pragma once
constexpr UINT kSmallW = 160, kSmallH = 100; constexpr LONGLONG kSecond = 10000000;

/* ---------- where does it repeat? ---------- */
struct Loop { int from = -1, to = -1; double apart = 0, moves = 0; bool exact = false, still = false; };
class Looks {                                                                      // every frame so far as a small grey picture, and how much any two differ
 public:
  std::vector<LONGLONG> at; std::vector<std::vector<BYTE>> px; std::vector<std::vector<float>> apart;
  static float Differ(const BYTE* a, const BYTE* b) { __m128i s = _mm_setzero_si128(); for (UINT i = 0; i < kSmallW * kSmallH; i += 16) s = _mm_add_epi64(s, _mm_sad_epu8(_mm_loadu_si128((const __m128i*)(a + i)), _mm_loadu_si128((const __m128i*)(b + i)))); return (float)((double)(_mm_cvtsi128_si64(s) + _mm_cvtsi128_si64(_mm_srli_si128(s, 8))) / (kSmallW * kSmallH)); }
  void Add(LONGLONG t, std::vector<BYTE> p) { std::vector<float> row(px.size()); for (size_t i = 0; i < px.size(); i++) row[i] = Differ(px[i].data(), p.data()); at.push_back(t); px.push_back(std::move(p)); apart.push_back(std::move(row)); }
  float D(int a, int b) const { return a == b ? 0 : a > b ? apart[a][b] : apart[b][a]; }
  double Moves() const { std::vector<float> d; for (size_t i = 1; i < at.size(); i++) d.push_back(apart[i][i - 1]); if (d.empty()) return 0; std::nth_element(d.begin(), d.begin() + d.size() / 2, d.end()); return d[d.size() / 2]; }
  // now: only a true repeat that has just been completed counts. Otherwise the best place there is, after everything was filmed.
  Loop Find(bool now, LONGLONG blend) const {
    Loop best; int n = (int)at.size(), reach = 12; if (n < 2) { best.still = true; return best; } best.moves = Moves(); float most = 0; for (int i = 1; i < n; i++) most = std::max(most, apart[i][0]); if (most < .25f) { best.still = true; return best; }
    double score = 1e9, m = best.moves + .02; for (int e = now ? std::max(reach, n - reach - 20) : reach; e < n - reach; e++) for (int s = reach; s < e; s++) {
      LONGLONG len = at[e] - at[s]; if (len < (now ? 75 : 40) * kSecond / 10) break; if (at[s] - at[0] < blend) continue; if (now ? D(s, e) > m * .9 : best.from >= 0 && D(s, e) > best.apart * 3 + m * 4) continue;
      double sum = 0, worst = 0; for (int k = -reach; k <= reach; k += 3) { double d = D(s + k, e + k); sum += d; worst = std::max(worst, d); } sum /= 2 * reach / 3 + 1;
      bool exact = sum < m * .6 && worst < m * 1.1; if (now && !exact) continue; double sec = len / 1e7, v = (sum + .05) * (exact ? .3 : 1) * (1 + .5 * std::max(0., (20 - sec) / 20));
      if (v < score) { score = v; best.from = s; best.to = e; best.apart = sum; best.exact = exact; } }
    return best;
  }
};

/* ---------- drawing ---------- */
class Studio {
 public:
  ComPtr<ID3D11Device> dev; ComPtr<ID3D11DeviceContext> ctx; ComPtr<IMFDXGIDeviceManager> mgr; UINT w, h;
  Studio(UINT w, UINT h) : w(w), h(h) {
    UINT token; NEED(MakeDevice(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY), 0, &dev, &ctx)); NEED(MFCreateDXGIDeviceManager(&token, &mgr)); NEED(mgr->ResetDevice(dev.Get(), token));
    NEED(dev->CreateVertexShader(k_record_vs, sizeof k_record_vs, nullptr, &vs)); struct { const BYTE* b; size_t n; ID3D11PixelShader** p; } all[] = {{k_record_y, sizeof k_record_y, &y}, {k_record_uv, sizeof k_record_uv, &uv}, {k_record_mixy, sizeof k_record_mixy, &mixy}, {k_record_mixuv, sizeof k_record_mixuv, &mixuv}, {k_record_small, sizeof k_record_small, &grey}}; for (auto& x : all) NEED(dev->CreatePixelShader(x.b, x.n, nullptr, x.p));
    D3D11_SAMPLER_DESC s{}; s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR; s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP; s.MaxLOD = FLT_MAX; NEED(dev->CreateSamplerState(&s, &smooth)); D3D11_BUFFER_DESC b{16, D3D11_USAGE_DEFAULT, D3D11_BIND_CONSTANT_BUFFER}; NEED(dev->CreateBuffer(&b, nullptr, &how));
    D3D11_TEXTURE2D_DESC t{kSmallW, kSmallH, 1, 1, DXGI_FORMAT_R8_UNORM, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_RENDER_TARGET}; NEED(dev->CreateTexture2D(&t, nullptr, &tiny)); NEED(dev->CreateRenderTargetView(tiny.Get(), nullptr, &tinyTo)); t.BindFlags = 0; t.Usage = D3D11_USAGE_STAGING; t.CPUAccessFlags = D3D11_CPU_ACCESS_READ; NEED(dev->CreateTexture2D(&t, nullptr, &tinyCpu));
    ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 2); a->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE); NEED(MFCreateVideoSampleAllocatorEx(IID_PPV_ARGS(&pool))); NEED(pool->SetDirectXManager(mgr.Get())); NEED(pool->InitializeSampleAllocatorEx(4, 16, a.Get(), Kind(30, 1).Get()));
  }
  ComPtr<IMFMediaType> Kind(UINT n, UINT d) {
    ComPtr<IMFMediaType> t; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, w, h); MFSetAttributeRatio(t.Get(), MF_MT_FRAME_RATE, n, d); MFSetAttributeRatio(t.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1); t->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    t->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709); t->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235); t->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709); t->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709); return t;
  }
  struct Frame { ComPtr<IMFSample> sample; ComPtr<ID3D11Texture2D> tex; UINT slice = 0; };
  Frame New() {
    Frame f; HRESULT hr = E_FAIL; for (int i = 0; i < 1500 && (hr = pool->AllocateSample(&f.sample)) == MF_E_SAMPLEALLOCATOR_EMPTY; i++) Sleep(2); NEED(hr);          // the encoder still has them all
    Texture(f.sample.Get(), f.tex, f.slice); ComPtr<IMFMediaBuffer> b; DWORD n = 0; NEED(f.sample->GetBufferByIndex(0, &b)); ComPtr<IMF2DBuffer> flat; NEED(b.As(&flat)); NEED(flat->GetContiguousLength(&n)); NEED(b->SetCurrentLength(n)); return f;
  }
  static void Texture(IMFSample* s, ComPtr<ID3D11Texture2D>& t, UINT& slice) { ComPtr<IMFMediaBuffer> b; NEED(s->GetBufferByIndex(0, &b)); ComPtr<IMFDXGIBuffer> g; NEED(b.As(&g)); NEED(g->GetResource(IID_PPV_ARGS(t.ReleaseAndGetAddressOf()))); NEED(g->GetSubresourceIndex(&slice)); }
  ComPtr<ID3D11ShaderResourceView> See(ID3D11Texture2D* t, UINT slice, DXGI_FORMAT f) { D3D11_SHADER_RESOURCE_VIEW_DESC d{}; d.Format = f; d.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY; d.Texture2DArray = {0, 1, slice, 1}; ComPtr<ID3D11ShaderResourceView> v; NEED(dev->CreateShaderResourceView(t, &d, &v)); return v; }
  void Onto(Frame& f, ID3D11PixelShader* luma, ID3D11PixelShader* chroma, float over) {
    float c[4] = {(float)w, (float)h, over, 0}; ctx->UpdateSubresource(how.Get(), 0, nullptr, c, 0, 0);
    for (int i = 0; i < 2; i++) { D3D11_RENDER_TARGET_VIEW_DESC d{}; d.Format = i ? DXGI_FORMAT_R8G8_UNORM : DXGI_FORMAT_R8_UNORM; d.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2DARRAY; d.Texture2DArray = {0, f.slice, 1}; ComPtr<ID3D11RenderTargetView> r; NEED(dev->CreateRenderTargetView(f.tex.Get(), &d, &r)); Pass(r.Get(), i ? w / 2 : w, i ? h / 2 : h, i ? chroma : luma); }
  }
  void FromScreen(Frame& f, ID3D11ShaderResourceView* bgra) { ctx->PSSetShaderResources(0, 1, &bgra); Onto(f, y.Get(), uv.Get(), 0); }
  void Mixed(Frame& f, Frame& a, Frame& b, float over) { ComPtr<ID3D11ShaderResourceView> v[] = {See(a.tex.Get(), a.slice, DXGI_FORMAT_R8_UNORM), See(a.tex.Get(), a.slice, DXGI_FORMAT_R8G8_UNORM), See(b.tex.Get(), b.slice, DXGI_FORMAT_R8_UNORM), See(b.tex.Get(), b.slice, DXGI_FORMAT_R8G8_UNORM)}; ID3D11ShaderResourceView* p[] = {v[0].Get(), v[1].Get(), v[2].Get(), v[3].Get()}; ctx->PSSetShaderResources(1, 4, p); Onto(f, mixy.Get(), mixuv.Get(), over); }
  std::vector<BYTE> Small(Frame& f) {
    auto v = See(f.tex.Get(), f.slice, DXGI_FORMAT_R8_UNORM); ID3D11ShaderResourceView* p = v.Get(); ctx->PSSetShaderResources(1, 1, &p); Pass(tinyTo.Get(), kSmallW, kSmallH, grey.Get()); ctx->CopyResource(tinyCpu.Get(), tiny.Get()); D3D11_MAPPED_SUBRESOURCE m; NEED(ctx->Map(tinyCpu.Get(), 0, D3D11_MAP_READ, 0, &m));
    std::vector<BYTE> o(kSmallW * kSmallH); for (UINT i = 0; i < kSmallH; i++) memcpy(&o[i * kSmallW], (BYTE*)m.pData + i * m.RowPitch, kSmallW); ctx->Unmap(tinyCpu.Get(), 0); return o;
  }
  Frame Keep(IMFSample* s) {                                                        // what the decoder made, in a picture of our own that can be drawn from
    ComPtr<ID3D11Texture2D> t; UINT slice; Texture(s, t, slice); D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); Frame f; d.ArraySize = d.MipLevels = 1; d.Usage = D3D11_USAGE_DEFAULT; d.CPUAccessFlags = d.MiscFlags = 0; d.BindFlags = D3D11_BIND_SHADER_RESOURCE; NEED(dev->CreateTexture2D(&d, nullptr, &f.tex)); ctx->CopySubresourceRegion(f.tex.Get(), 0, 0, 0, 0, t.Get(), slice, nullptr); return f;
  }
  ComPtr<IMFSinkWriter> Writer(const std::wstring& out, UINT fps, UINT32 bits, DWORD* v) {
    ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 3); a->SetUnknown(MF_SINK_WRITER_D3D_MANAGER, mgr.Get()); a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE); a->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE); ComPtr<IMFSinkWriter> wr; NEED(MFCreateSinkWriterFromURL(out.c_str(), nullptr, a.Get(), &wr));
    auto t = Kind(fps, 1); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_HEVC); t->SetUINT32(MF_MT_AVG_BITRATE, bits); NEED(wr->AddStream(t.Get(), v));
    ComPtr<IMFAttributes> q; MFCreateAttributes(&q, 5); q->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_PeakConstrainedVBR); q->SetUINT32(CODECAPI_AVEncCommonMeanBitRate, bits); q->SetUINT32(CODECAPI_AVEncCommonMaxBitRate, bits * 2); q->SetUINT32(CODECAPI_AVEncMPVGOPSize, fps * 2); q->SetUINT32(CODECAPI_AVEncCommonQualityVsSpeed, 100);
    if (FAILED(wr->SetInputMediaType(*v, Kind(fps, 1).Get(), q.Get()))) NEED(wr->SetInputMediaType(*v, Kind(fps, 1).Get(), nullptr)); NEED(wr->BeginWriting()); return wr;
  }

 private:
  ComPtr<ID3D11VertexShader> vs; ComPtr<ID3D11PixelShader> y, uv, mixy, mixuv, grey; ComPtr<ID3D11SamplerState> smooth; ComPtr<ID3D11Buffer> how; ComPtr<ID3D11Texture2D> tiny, tinyCpu; ComPtr<ID3D11RenderTargetView> tinyTo; ComPtr<IMFVideoSampleAllocatorEx> pool;
  void Pass(ID3D11RenderTargetView* to, UINT tw, UINT th, ID3D11PixelShader* ps) {
    D3D11_VIEWPORT vp{0, 0, (float)tw, (float)th, 0, 1}; ID3D11SamplerState* s = smooth.Get(); ID3D11Buffer* b = how.Get(); ctx->OMSetRenderTargets(1, &to, nullptr); ctx->RSSetViewports(1, &vp); ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST); ctx->VSSetShader(vs.Get(), nullptr, 0); ctx->PSSetShader(ps, nullptr, 0); ctx->PSSetSamplers(0, 1, &s); ctx->PSSetConstantBuffers(0, 1, &b); ctx->Draw(3, 0);
    ID3D11RenderTargetView* none = nullptr; ctx->OMSetRenderTargets(1, &none, nullptr);
  }
};

/* ---------- reading a recording back, frame by frame, from any moment ---------- */
struct Reel {
  Studio& st; ComPtr<IMFSourceReader> rd; Studio::Frame now; LONGLONG at = -1; bool over = false;
  Reel(Studio& s, const std::wstring& file) : st(s) {
    ComPtr<IMFAttributes> a; MFCreateAttributes(&a, 3); a->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, s.mgr.Get()); a->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE); a->SetUINT32(MF_SOURCE_READER_ENABLE_ADVANCED_VIDEO_PROCESSING, TRUE); NEED(MFCreateSourceReaderFromURL(file.c_str(), a.Get(), &rd));
    NEED(rd->SetStreamSelection((DWORD)MF_SOURCE_READER_ALL_STREAMS, FALSE)); NEED(rd->SetStreamSelection(kVideo, TRUE)); ComPtr<IMFMediaType> t; MFCreateMediaType(&t); t->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video); t->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12); MFSetAttributeSize(t.Get(), MF_MT_FRAME_SIZE, s.w, s.h); NEED(rd->SetCurrentMediaType(kVideo, nullptr, t.Get()));
  }
  void Go(LONGLONG t) { PROPVARIANT p; PropVariantInit(&p); p.vt = VT_I8; p.hVal.QuadPart = std::max(0ll, t); NEED(rd->SetCurrentPosition(GUID_NULL, p)); at = -1; over = false; }
  bool Next(bool keep = true) {
    for (;;) { DWORD flags = 0; LONGLONG t = 0; ComPtr<IMFSample> s; NEED(rd->ReadSample(kVideo, 0, nullptr, &flags, &t, &s)); if (flags & MF_SOURCE_READERF_ERROR) throw Failed{MF_E_INVALID_STREAM_DATA, "read back"}; if (flags & MF_SOURCE_READERF_ENDOFSTREAM) { over = true; return false; } if (!s) continue; at = t; last = s; if (keep) now = st.Keep(s.Get()); return true; }
  }
  void Until(LONGLONG t) { bool any = false; while (at < t && Next(false)) any = true; if (any && last) now = st.Keep(last.Get()); }          // the first frame from that moment on

 private:
  ComPtr<IMFSample> last;
};

/* ---------- Wallpaper Engine, out of sight ---------- */
constexpr wchar_t kFilm[] = L"Backdrop recording"; HANDLE g_cast; HWND g_film; RECT g_filmAt;
bool InCast(DWORD pid) { BOOL in = FALSE; if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) { IsProcessInJob(p, g_cast, &in); CloseHandle(p); } return in; }
void Hide(HWND h) {                                                                // our window goes far off every screen, without a frame; anything else of theirs stays shut
  DWORD pid = 0; GetWindowThreadProcessId(h, &pid); if (GetAncestor(h, GA_ROOT) != h || !InCast(pid)) return; wchar_t t[64]{}; GetWindowText(h, t, 64); if (wcscmp(t, kFilm)) { if (IsWindowVisible(h)) ShowWindowAsync(h, SW_HIDE); return; }
  if (g_film == h) return; g_film = h; SetWindowLongPtr(h, GWL_EXSTYLE, (GetWindowLongPtr(h, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE) & ~(LONG_PTR)WS_EX_APPWINDOW); SetWindowLongPtr(h, GWL_STYLE, (GetWindowLongPtr(h, GWL_STYLE) & ~(LONG_PTR)(WS_CAPTION | WS_THICKFRAME | WS_SYSMENU | WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) | WS_POPUP);
  SetWindowPos(h, HWND_BOTTOM, g_filmAt.left, g_filmAt.top, g_filmAt.right - g_filmAt.left, g_filmAt.bottom - g_filmAt.top, SWP_NOACTIVATE | SWP_FRAMECHANGED | SWP_SHOWWINDOW);
}
void NoIcon() {                                                                   // ours needs no icon beside the clock. It may put it there more than once
  static HWND h; static ULONGLONG next; static bool gone; ULONGLONG now = GetTickCount64(); if (now < next) return; next = now + (gone ? 200 : 0); DWORD pid = 0;
  if (!h) for (HWND w = nullptr; !h && (w = FindWindowEx(nullptr, w, L"WPETrayWindow", nullptr));) if (GetWindowThreadProcessId(w, &pid) && InCast(pid)) h = w;
  NOTIFYICONDATA n{sizeof n}; n.hWnd = h; n.uID = 1000; if (h && Shell_NotifyIcon(NIM_DELETE, &n)) gone = true;
}
/* It always starts its own window program too, which would keep a browser cache in his installation: that is frozen before it has begun (ended, it would be missed and complained about) */
struct NoUi {
  HANDLE port = CreateIoCompletionPort(INVALID_HANDLE_VALUE, nullptr, 0, 1); std::thread t;
  NoUi() {
    JOBOBJECT_ASSOCIATE_COMPLETION_PORT a{nullptr, port}; SetInformationJobObject(g_cast, JobObjectAssociateCompletionPortInformation, &a, sizeof a);
    t = std::thread([p = port] { auto freeze = (LONG(NTAPI*)(HANDLE))GetProcAddress(GetModuleHandle(L"ntdll.dll"), "NtSuspendProcess"); for (;;) {
      DWORD what; ULONG_PTR key = 0; OVERLAPPED* pid; if (!GetQueuedCompletionStatus(p, &what, &key, &pid, 10)) { NoIcon(); continue; } if (key) return; if (what != JOB_OBJECT_MSG_NEW_PROCESS) continue; HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SUSPEND_RESUME, FALSE, (DWORD)(ULONG_PTR)pid); wchar_t b[MAX_PATH * 2]{}; DWORD n = _countof(b); if (!h) continue;
      if (QueryFullProcessImageName(h, 0, b, &n) && n > 15 && !_wcsicmp(b + n - 15, L"wallpaperui.exe") && freeze) printf("its own window program was frozen: %ld\n", freeze(h)); CloseHandle(h); } });
  }
  ~NoUi() { PostQueuedCompletionStatus(port, 0, 1, nullptr); t.join(); CloseHandle(port); }
};
/* Drawing four times as many pixels as needed is a lot for the small graphics chip: our copy of the program gets the big one, where there is one */
struct BigChip {
  static constexpr wchar_t key[] = L"Software\\Microsoft\\DirectX\\UserGpuPreferences"; std::wstring exe; static constexpr wchar_t big[] = L"GpuPreference=2;";
  BigChip(const std::wstring& exe) : exe(exe) { RegSetKeyValue(HKEY_CURRENT_USER, key, exe.c_str(), REG_SZ, big, sizeof big); } ~BigChip() { RegDeleteKeyValue(HKEY_CURRENT_USER, key, exe.c_str()); }
};
HWND g_front;                                                                     // what he was working in
void CALLBACK OnTheirs(HWINEVENTHOOK, DWORD ev, HWND h, LONG obj, LONG child, DWORD thread, DWORD) {
  if (obj != OBJID_WINDOW || child != CHILDID_SELF || !h) return; if (ev != EVENT_SYSTEM_FOREGROUND) return Hide(h);
  DWORD pid = 0; GetWindowThreadProcessId(h, &pid); if (!InCast(pid)) { g_front = h; return; } Hide(h); if (!g_front || GetForegroundWindow() != h) return;                // the keyboard goes straight back to where it was
  DWORD me = GetCurrentThreadId(); AttachThreadInput(me, thread, TRUE); SetForegroundWindow(g_front); AttachThreadInput(me, thread, FALSE); printf("gave the front back\n");
}

class Hush : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IAudioSessionNotification> {        // mutes their sound the moment there is any
 public:
  static void Quiet(IAudioSessionControl* c) { ComPtr<IAudioSessionControl2> two; DWORD pid = 0; ComPtr<ISimpleAudioVolume> v; if (c && SUCCEEDED(c->QueryInterface(IID_PPV_ARGS(&two))) && SUCCEEDED(two->GetProcessId(&pid)) && InCast(pid) && SUCCEEDED(two.As(&v))) v->SetMute(TRUE, nullptr); }
  HRESULT STDMETHODCALLTYPE OnSessionCreated(IAudioSessionControl* c) override { Quiet(c); return S_OK; }
};

std::wstring TextIn(const wchar_t* file) { std::string s; HANDLE h = CreateFile(file, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return L""; char b[4096]; DWORD n; while (ReadFile(h, b, sizeof b, &n, nullptr) && n) s.append(b, n); CloseHandle(h); return Widen(s); }
std::wstring Slashes(std::wstring s) { for (auto& c : s) if (c == L'\\') c = L'/'; return s; }
bool LinkTo(const std::wstring& link, const std::wstring& to) {                    // a folder that is really another one (a "junction"); needs no special rights
  if (!CreateDirectory(link.c_str(), nullptr)) return false; HANDLE h = CreateFile(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS, nullptr); if (h == INVALID_HANDLE_VALUE) return false;
  std::wstring sub = L"\\??\\" + to; struct Head { DWORD tag; WORD bytes, zero, subAt, subLen, showAt, showLen; }; std::vector<BYTE> b(sizeof(Head) + (sub.size() + to.size() + 2) * 2); auto* d = (Head*)b.data(); auto* p = (wchar_t*)(b.data() + sizeof(Head));
  d->tag = IO_REPARSE_TAG_MOUNT_POINT; d->bytes = (WORD)(b.size() - 8); d->subAt = 0; d->subLen = (WORD)(sub.size() * 2); d->showAt = (WORD)(sub.size() * 2 + 2); d->showLen = (WORD)(to.size() * 2); memcpy(p, sub.data(), sub.size() * 2); memcpy(p + sub.size() + 1, to.data(), to.size() * 2);
  DWORD n; BOOL ok = DeviceIoControl(h, FSCTL_SET_REPARSE_POINT, b.data(), (DWORD)b.size(), nullptr, 0, &n, nullptr); CloseHandle(h); if (!ok) RemoveDirectory(link.c_str()); return ok;
}
void MakeRoom(const std::wstring& we, const std::wstring& room, UINT fps) {
  Unlink(room); CreateDirectory(room.c_str(), nullptr); WIN32_FIND_DATA d; HANDLE h = FindFirstFile((we + L"\\*").c_str(), &d); if (h == INVALID_HANDLE_VALUE) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "engine folder"};
  do { std::wstring n = d.cFileName; if (n[0] == L'.' || !_wcsicmp(n.c_str(), L"config_backups")) continue; if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) { if (!LinkTo(room + L"\\" + n, we + L"\\" + n)) { DWORD e = GetLastError(); FindClose(h); throw Failed{HRESULT_FROM_WIN32(e), "link"}; } } } while (FindNextFile(h, &d)); FindClose(h);
  for (auto* f : {L"\\wallpaper64.exe", L"\\version.json", L"\\ChromaAppInfo.xml"}) if (GetFileAttributes((we + f).c_str()) != INVALID_FILE_ATTRIBUTES && !CopyFile((we + f).c_str(), (room + f).c_str(), FALSE)) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "engine copy"};
  wchar_t user[256] = L"user"; DWORD n = 256; GetUserName(user, &n); std::string s = "{\"?installdirectory\":" + Quoted(Slashes(room)) + "," + Quoted(std::wstring_view(user)) + ":{\"version\":6,\"general\":{\"user\":{\"fps\":" + std::to_string(fps)
    + ",\"autostart\":false,\"autostartscheduler\":false,\"autostartx64\":false,\"hasshownwelcomedialog\":true,\"hasshownhighprioritywarning\":true,\"safemode\":true,\"language\":\"default\",\"loglevel\":\"error\",\"preset\":\"custom\",\"msaa\":\"x4\",\"postprocessing\":\"ultra\",\"resolution\":\"full\",\"reflection\":true,\"shadows\":\"high\",\"volumetrics\":\"high\",\"processpriority\":\"normal\",\"highprecisiontimer\":true"
      ",\"playbackaudio\":\"run\",\"playbackfocus\":\"run\",\"playbackfullscreen\":\"run\",\"playbackmaximized\":\"run\",\"playbackonbattery\":\"run\",\"playbacksleep\":\"run\",\"overridewallpaper\":false,\"overridelockscreen\":false,\"adjustdwmcolormode\":\"disabled\",\"mediaintegration\":false,\"audioinputdevice\":\"none\",\"audioinputvolume\":0,\"iconopacity\":100,\"videoframework\":\"mfEngine\",\"videohardwareacceleration\":true},\"wallpaperconfig\":{\"layout\":0,\"profile\":null,\"selectedwallpapers\":{}},\"playlists\":[]},\"wproperties\":{}}}";
  HANDLE c = CreateFile((room + L"\\config.json").c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (c == INVALID_HANDLE_VALUE) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "settings"}; DWORD wrote; WriteFile(c, s.data(), (DWORD)s.size(), &wrote, nullptr); CloseHandle(c);
}
bool EngineOpen(const std::wstring& room) {                                        // it only ever runs once: if he has it open, ours would only pass its orders on to his
  for (int i = 0;; i++) {
    HANDLE s = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0); PROCESSENTRY32 e{sizeof e}; bool his = false, ours = false; if (s == INVALID_HANDLE_VALUE) return false;
    for (BOOL k = Process32First(s, &e); k; k = Process32Next(s, &e)) { if (_wcsicmp(e.szExeFile, L"wallpaper64.exe") && _wcsicmp(e.szExeFile, L"wallpaper32.exe")) continue; wchar_t b[MAX_PATH * 2]{}; DWORD n = _countof(b); if (HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID)) { QueryFullProcessImageName(p, 0, b, &n); CloseHandle(p); } (_wcsnicmp(b, room.c_str(), room.size()) ? his : ours) = true; }
    CloseHandle(s); if (his || !ours || i > 40) return his || ours; Sleep(100);                       // the one from a recording that was broken off is still closing
  }
}

/* ---------- filming a window ---------- */
namespace cap = ABI::Windows::Graphics::Capture; using Microsoft::WRL::Wrappers::HStringReference;
template <class T> ComPtr<T> Factory(const wchar_t* name) { ComPtr<T> f; NEED(RoGetActivationFactory(HStringReference(name).Get(), IID_PPV_ARGS(&f))); return f; }
struct Film {
  using Pool = cap::Direct3D11CaptureFramePool; ComPtr<cap::IDirect3D11CaptureFramePool> pool; ComPtr<cap::IGraphicsCaptureSession> session; HANDLE ready = CreateEvent(nullptr, FALSE, FALSE, nullptr); EventRegistrationToken token{}; LONGLONG at = 0; SIZE size{};
  Film(HWND h, ID3D11Device* dev) {
    ComPtr<IDXGIDevice> dx; NEED(dev->QueryInterface(IID_PPV_ARGS(&dx))); ComPtr<IInspectable> i; NEED(CreateDirect3D11DeviceFromDXGIDevice(dx.Get(), &i)); ComPtr<ABI::Windows::Graphics::DirectX::Direct3D11::IDirect3DDevice> d; NEED(i.As(&d));
    ComPtr<cap::IGraphicsCaptureItem> item; NEED(Factory<IGraphicsCaptureItemInterop>(RuntimeClass_Windows_Graphics_Capture_GraphicsCaptureItem)->CreateForWindow(h, IID_PPV_ARGS(&item))); ABI::Windows::Graphics::SizeInt32 s; NEED(item->get_Size(&s)); size = {s.Width, s.Height};
    NEED(Factory<cap::IDirect3D11CaptureFramePoolStatics2>(RuntimeClass_Windows_Graphics_Capture_Direct3D11CaptureFramePool)->CreateFreeThreaded(d.Get(), ABI::Windows::Graphics::DirectX::DirectXPixelFormat_B8G8R8A8UIntNormalized, 3, s, &pool));
    HANDLE e = ready; using Handler = ABI::Windows::Foundation::ITypedEventHandler<Pool*, IInspectable*>; auto f = Microsoft::WRL::Callback<Microsoft::WRL::Implements<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, Handler, Microsoft::WRL::FtmBase>>([e](cap::IDirect3D11CaptureFramePool*, IInspectable*) -> HRESULT { SetEvent(e); return S_OK; }); NEED(pool->add_FrameArrived(f.Get(), &token));
    NEED(pool->CreateCaptureSession(item.Get(), &session)); ComPtr<cap::IGraphicsCaptureSession2> two; if (SUCCEEDED(session.As(&two))) two->put_IsCursorCaptureEnabled(false); ComPtr<cap::IGraphicsCaptureSession3> three; if (SUCCEEDED(session.As(&three))) three->put_IsBorderRequired(false); NEED(session->StartCapture());
  }
  ~Film() { if (pool) pool->remove_FrameArrived(token); for (IUnknown* u : {(IUnknown*)session.Get(), (IUnknown*)pool.Get()}) if (ComPtr<ABI::Windows::Foundation::IClosable> c; u && SUCCEEDED(u->QueryInterface(IID_PPV_ARGS(&c)))) c->Close(); CloseHandle(ready); }
  bool Next(ComPtr<cap::IDirect3D11CaptureFrame>& f, ComPtr<ID3D11Texture2D>& t) {
    f.Reset(); if (FAILED(pool->TryGetNextFrame(&f)) || !f) return false; ABI::Windows::Foundation::TimeSpan s; f->get_SystemRelativeTime(&s); at = s.Duration; ABI::Windows::Graphics::SizeInt32 c; f->get_ContentSize(&c); size = {c.Width, c.Height};
    ComPtr<ABI::Windows::Graphics::DirectX::Direct3D11::IDirect3DSurface> su; NEED(f->get_Surface(&su)); ComPtr<Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess> ac; NEED(su.As(&ac)); NEED(ac->GetInterface(IID_PPV_ARGS(t.ReleaseAndGetAddressOf()))); return true;
  }
};

/* ---------- one recording, from start to finish ---------- */
constexpr LONGLONG kMostFilm = 40 * kSecond, kWarm = kSecond, kBlendLong = 14 * kSecond / 10, kBlendShort = 3 * kSecond / 10;
struct Report { HWND to; WPARAM number; int told = -1; void operator()(double pct) { int p = (int)std::clamp(pct, 0., 99.); if (p != told && to) { told = p; PostMessage(to, WM_BD_COPY, number, p); } } void Seen() { if (to) PostMessage(to, WM_BD_COPY, number, kSeen); } };

int Finish(Studio& st, const std::wstring& take, const Looks& looks, Loop loop, UINT fps, const std::wstring& out, Report& tell) {
  LONGLONG from = looks.at[loop.from], to = looks.at[loop.to], half = kSecond / fps / 2, blend = std::min(loop.exact ? kBlendShort : loop.apart > loop.moves * 5 + 1 ? kBlendLong * 3 / 2 : kBlendLong, from - looks.at[0]); blend = std::min(blend, (to - from) / 3);
  std::wstring part = out + L".part.mp4"; UINT32 bits = (UINT32)std::clamp(st.w * (double)st.h * fps * .085, 3e6, 24e6); DWORD v = 0; auto wr = st.Writer(part, fps, bits, &v); Reel a(st, take), b(st, take); a.Go(from); a.Until(from - half); b.Go(from - blend); UINT frames = 0; LONGLONG end = 0;
  while (!a.over && a.at < to - half) {
    float over = 0; if (a.at >= to - blend) { b.Until(a.at - (to - from) - half); double x = std::clamp((double)(a.at - (to - blend)) / blend, 0., 1.); over = (float)(x * x * (3 - 2 * x)); }
    auto f = st.New(); st.Mixed(f, a.now, over > 0 && b.now.tex ? b.now : a.now, over); LONGLONG t = std::max(0ll, a.at - from); bool more = a.Next(); LONGLONG until = more ? std::min(a.at, to) - from : to - from; f.sample->SetSampleTime(t); f.sample->SetSampleDuration(std::max(1ll, until - t)); NEED(wr->WriteSample(v, f.sample.Get())); frames++; end = until; tell(82 + 17. * t / (to - from));
  }
  NEED(wr->Finalize()); wr.Reset(); if (frames < 2) throw Failed{MF_E_INVALID_STREAM_DATA, "nothing to cut"}; ComPtr<IMFSourceReader> check; NEED(MFCreateSourceReaderFromURL(part.c_str(), nullptr, &check)); if (std::llabs(LengthOf(check.Get()) - end) > 5000000) throw Failed{MF_E_INVALID_STREAM_DATA, "the recording has another length"}; check.Reset();
  if (!MoveFileEx(part.c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING)) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "rename"}; printf("made %u frames, %.1f s, %.1f MB, blend %.1f s\n", frames, end / 1e7, SizeOf(out.c_str()) / 1048576., blend / 1e7); return PX_OK;
}
int Cut(Studio& st, const std::wstring& take, const Looks& looks, UINT fps, const std::wstring& out, Report& tell) {
  Loop l = looks.Find(false, kBlendLong); printf("%zu frames, %.1f s, moves %.3f, ", looks.at.size(), looks.at.empty() ? 0. : (looks.at.back() - looks.at[0]) / 1e7, l.moves); if (l.still) { printf("nothing moves\n"); return PX_ENOUGH; } if (l.from < 0) throw Failed{MF_E_INVALID_STREAM_DATA, "too short"};
  printf("loop %.2f to %.2f s, apart %.3f%s\n", (looks.at[l.from] - looks.at[0]) / 1e7, (looks.at[l.to] - looks.at[0]) / 1e7, l.apart, l.exact ? ", a true repeat" : ""); return Finish(st, take, looks, l, fps, out, tell);
}

int Record(const wchar_t* project, const std::wstring& out, UINT w, UINT h, UINT fps, Report tell, const std::wstring& we, const std::wstring& room, const std::wstring& options, const std::wstring& picture) {
  w &= ~1u; h &= ~1u; fps = std::clamp(fps, 10u, 60u); std::wstring take = out + L".take.part.mp4", still = out.substr(0, out.size() - 4) + L".jpg"; tell(0);
  auto env = [](const wchar_t* k) { wchar_t b[MAX_PATH]; DWORD n = GetEnvironmentVariable(k, b, MAX_PATH); return std::wstring(b, n < MAX_PATH ? n : 0); };
  if (std::wstring ready = env(L"BACKDROP_TEST_TAKE"); !ready.empty()) {            // tests of the other parts: a recording that is there already, its first picture, how long it takes, and what to end with
    int wait = _wtoi(env(L"BACKDROP_TEST_WAIT").c_str()), code = _wtoi(env(L"BACKDROP_TEST_CODE").c_str()); if (code == PX_ENGINE_OPEN || code == PX_NO_ENGINE) return code; Sleep(wait / 4);
    for (auto& to : {still, picture}) if (!to.empty()) CopyFile(env(L"BACKDROP_TEST_STILL").c_str(), to.c_str(), FALSE); tell.Seen(); for (int i = 0; i < 20; i++) { Sleep(wait / 27); tell(5 + i * 4); } return code ? code : CopyFile(ready.c_str(), (out + L".part.mp4").c_str(), FALSE) && MoveFileEx((out + L".part.mp4").c_str(), out.c_str(), MOVEFILE_REPLACE_EXISTING) ? PX_OK : PX_BAD_FILE;
  }
  if (GetFileAttributes((we + L"\\wallpaper64.exe").c_str()) == INVALID_FILE_ATTRIBUTES) return PX_NO_ENGINE; if (EngineOpen(room)) return PX_ENGINE_OPEN; Studio st(w, h); Looks looks; MakeRoom(we, room, fps * 2); tell(1); wchar_t len[8]; const LONGLONG most = GetEnvironmentVariable(L"BACKDROP_TEST_FILM", len, 8) ? _wtoi(len) * kSecond : kMostFilm;          // drawn twice as often as it is filmed: every moment that is wanted is there
  g_cast = CreateJobObject(nullptr, nullptr); JOBOBJECT_EXTENDED_LIMIT_INFORMATION j{}; j.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_PRIORITY_CLASS; j.BasicLimitInformation.PriorityClass = BELOW_NORMAL_PRIORITY_CLASS; SetInformationJobObject(g_cast, JobObjectExtendedLimitInformation, &j, sizeof j);
  NoUi noUi; BigChip chip(room + L"\\wallpaper64.exe");
  auto hook = [](DWORD from, DWORD to) { return SetWinEventHook(from, to, nullptr, OnTheirs, 0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS); }; g_front = GetForegroundWindow();
  struct End { const std::wstring& room; HWINEVENTHOOK a, b, c; ~End() { for (auto x : {a, b, c}) UnhookWinEvent(x); TerminateJobObject(g_cast, 0); CloseHandle(g_cast); g_cast = nullptr; Unlink(room); } } end{room, hook(EVENT_OBJECT_CREATE, EVENT_OBJECT_SHOW), hook(EVENT_OBJECT_NAMECHANGE, EVENT_OBJECT_NAMECHANGE), hook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND)};
  ComPtr<IMMDeviceEnumerator> devices; ComPtr<IMMDevice> speaker; ComPtr<IAudioSessionManager2> sounds; ComPtr<IAudioSessionEnumerator> list; auto hush = Microsoft::WRL::Make<Hush>(); if (SUCCEEDED(CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&devices))) && SUCCEEDED(devices->GetDefaultAudioEndpoint(eRender, eMultimedia, &speaker)) && SUCCEEDED(speaker->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL, nullptr, (void**)sounds.GetAddressOf()))) { int n; if (SUCCEEDED(sounds->GetSessionEnumerator(&list))) list->GetCount(&n); sounds->RegisterSessionNotification(hush.Get()); }

  DWORD v = 0; ComPtr<IMFSinkWriter> wr = st.Writer(take, fps, (UINT32)std::clamp(w * (double)h * fps * .4, 12e6, 80e6), &v);             // takes seconds to start, and again for its first pictures: done before the engine is there, whose window and icon have to go at once
  for (int i = 0; i < 10; i++) { auto b = st.New(); b.sample->SetSampleTime(i * kWarm / 20); b.sample->SetSampleDuration(kWarm / 20); NEED(wr->WriteSample(v, b.sample.Get())); }
  g_filmAt = {-16000, -16000, -16000 + (LONG)w, -16000 + (LONG)h}; SetEnvironmentVariable(L"SteamAppId", L"431960"); SetEnvironmentVariable(L"SteamGameId", L"431960"); std::wstring exe = room + L"\\wallpaper64.exe", args = L"\"" + exe + L"\" -silent -nowallpapers -control openWallpaper -file \"" + Slashes(project) + L"\" -playInWindow \"" + kFilm + L"\" -width " + std::to_wstring(w) + L" -height " + std::to_wstring(h);
  STARTUPINFOEX si{}; si.StartupInfo.cb = sizeof si; si.StartupInfo.dwFlags = STARTF_FORCEOFFFEEDBACK | STARTF_USESHOWWINDOW | STARTF_USEPOSITION; si.StartupInfo.wShowWindow = SW_HIDE; si.StartupInfo.dwX = (DWORD)g_filmAt.left; si.StartupInfo.dwY = (DWORD)g_filmAt.top; SIZE_T z = 0; InitializeProcThreadAttributeList(nullptr, 1, 0, &z); std::vector<BYTE> mem(z); si.lpAttributeList = (LPPROC_THREAD_ATTRIBUTE_LIST)mem.data();
  if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &z) || !UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_JOB_LIST, &g_cast, sizeof g_cast, nullptr, nullptr)) throw Failed{HRESULT_FROM_WIN32(GetLastError()), "start"}; PROCESS_INFORMATION pi{}; BOOL ok = CreateProcess(exe.c_str(), args.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr, room.c_str(), &si.StartupInfo, &pi); DWORD err = GetLastError(); auto order = [&](const std::wstring& words) { std::wstring a = L"\"" + exe + L"\" " + words; PROCESS_INFORMATION q{}; if (CreateProcess(exe.c_str(), a.data(), nullptr, nullptr, FALSE, EXTENDED_STARTUPINFO_PRESENT, nullptr, room.c_str(), &si.StartupInfo, &q)) { CloseHandle(q.hThread); CloseHandle(q.hProcess); } }; if (!ok) throw Failed{HRESULT_FROM_WIN32(err), "start"}; CloseHandle(pi.hThread); struct Shut { HANDLE h; ~Shut() { CloseHandle(h); } } shut{pi.hProcess};

  ULONGLONG t0 = GetTickCount64(), lookAt = 0, shownAt = 0; std::unique_ptr<Film> film; ComPtr<cap::IDirect3D11CaptureFrame> f; ComPtr<ID3D11Texture2D> t, mine; ComPtr<ID3D11ShaderResourceView> see; LONGLONG zero = 0, next = 0, last = -1; Studio::Frame held; bool stop = false, rolling = false; std::thread saving; struct Join { std::thread& t; ~Join() { if (t.joinable()) t.join(); } } join{saving}; LONGLONG was = 0, worst = 0; int good = 0, came = 0; double busy = 0; LARGE_INTEGER hz, q0, q2; QueryPerformanceFrequency(&hz);
  auto put = [&](LONGLONG until) { if (!held.sample) return; held.sample->SetSampleTime(last); held.sample->SetSampleDuration(std::max(1ll, until - last)); NEED(wr->WriteSample(v, held.sample.Get())); held = {}; };
  while (!stop) {
    HANDLE hs[2] = {pi.hProcess, film ? film->ready : pi.hProcess}; DWORD r = MsgWaitForMultipleObjects(film ? 2 : 1, hs, FALSE, 100, QS_ALLINPUT); MSG m; while (PeekMessage(&m, nullptr, 0, 0, PM_REMOVE)) { if (m.message == WM_QUIT) return PX_BAD_FILE; DispatchMessage(&m); } if (r == WAIT_OBJECT_0) throw Failed{E_ABORT, "the engine ended"};
    ULONGLONG now = GetTickCount64(); if (!rolling && now - t0 > 45000) throw Failed{MF_E_INVALID_STREAM_DATA, "nothing to see"}; if (!film) { if (g_film && IsWindowVisible(g_film)) { RECT c; GetClientRect(g_film, &c); printf("window %ldx%ld after %llu ms\n", c.right, c.bottom, now - t0); film = std::make_unique<Film>(g_film, st.dev.Get()); shownAt = now; if (!options.empty()) order(L"-control applyProperties -properties RAW~(" + options + L")~END -location \"" + kFilm + L"\""); } continue; }
    while (!stop && film->Next(f, t)) {
      D3D11_TEXTURE2D_DESC d; t->GetDesc(&d); if (!mine) { D3D11_TEXTURE2D_DESC o{w, h, 1, 1, d.Format, {1, 0}, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE}; NEED(st.dev->CreateTexture2D(&o, nullptr, &mine)); NEED(st.dev->CreateShaderResourceView(mine.Get(), nullptr, &see)); } LONGLONG at = film->at; came++; QueryPerformanceCounter(&q0); if (rolling) { LONGLONG g = (at - was) / 10000; was = at; if (looks.at.size()) worst = std::max(worst, g); }
      if (at < next - kSecond / fps / 4 && rolling) continue; D3D11_BOX box{0, 0, 0, std::min(w, d.Width), std::min(h, d.Height), 1}; st.ctx->CopySubresourceRegion(mine.Get(), 0, 0, 0, 0, t.Get(), 0, &box); f.Reset();
      if (!rolling) {                                                                     // wait until it has drawn something, and a little longer for what fades in
        if (now - lookAt < 200) continue; lookAt = now; auto p = st.New(); st.FromScreen(p, see.Get()); auto s = st.Small(p); double sum = 0, sq = 0; for (BYTE b : s) { sum += b; sq += (double)b * b; } sum /= s.size(); bool there = sq / s.size() - sum * sum > 9; good = there ? good + 1 : 0; if (good < 8 || now - shownAt < 2500) { tell(1 + std::min(4., (now - t0) / 2000.)); continue; }
        D3D11_TEXTURE2D_DESC o{w, h, 1, 1, d.Format, {1, 0}, D3D11_USAGE_STAGING, 0, D3D11_CPU_ACCESS_READ}; ComPtr<ID3D11Texture2D> cpu; NEED(st.dev->CreateTexture2D(&o, nullptr, &cpu)); st.ctx->CopyResource(cpu.Get(), mine.Get()); D3D11_MAPPED_SUBRESOURCE q; NEED(st.ctx->Map(cpu.Get(), 0, D3D11_MAP_READ, 0, &q)); ComPtr<IWICBitmap> bmp; NEED(g_wic->CreateBitmapFromMemory(w, h, GUID_WICPixelFormat32bppBGR, q.RowPitch, q.RowPitch * h, (BYTE*)q.pData, &bmp)); st.ctx->Unmap(cpu.Get(), 0);
        saving = std::thread([bmp, still, picture, h, &tell, t0] { try { SaveJpeg(bmp.Get(), still.c_str(), h, .96f); tell.Seen(); if (!picture.empty()) SaveJpeg(bmp.Get(), picture.c_str()); printf("first picture after %llu ms\n", GetTickCount64() - t0); } catch (const Failed& x) { printf("no first picture: %s\n", x.at); } }); rolling = true; zero = -1; continue;          // filming mustn't wait for it
      }
      if (zero < 0) { if (now - lookAt < 700) continue; zero = at - kWarm; next = at; } put(at - zero); held = st.New(); st.FromScreen(held, see.Get()); last = at - zero; next = std::max(next + kSecond / fps, at + kSecond / fps / 2); looks.Add(last, st.Small(held)); QueryPerformanceCounter(&q2); busy += (double)(q2.QuadPart - q0.QuadPart) / hz.QuadPart; tell(5 + 75. * (last - kWarm) / most);
      if (looks.at.size() % 15 == 0 && last > 10 * kSecond && looks.Find(true, kBlendShort).from >= 0) stop = true; else if (last - kWarm >= most) stop = true;
    }
    if (rolling && (now - t0 > 60000 || (looks.at.size() < 8 && now - lookAt > 9000))) stop = true;                // it stands still
  }
  if (looks.at.size() < 2) { printf("nothing moves\n"); return PX_ENOUGH; } put(last + kSecond / fps); film.reset(); NEED(wr->Finalize()); wr.Reset(); printf("filmed %zu frames in %.1f s, %d came, longest gap %lld ms, %.1f ms of work each\n", looks.at.size(), last / 1e7, came, worst, busy * 1000 / looks.at.size()); TerminateJobObject(g_cast, 0); tell(81);
  int code = Cut(st, take, looks, fps, out, tell); DeleteFile(take.c_str()); return code;
}
