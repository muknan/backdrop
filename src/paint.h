// Takes the wallpaper's colour to Windows and its picture to the lock screen, and puts back what was there before. Part of copier.cpp.
//
//   copier.exe paint <w> <h> <what> <folder>     what: c (colour), l (lock screen) or both. The picture comes as shared memory: it is exactly what the desktop shows
//   copier.exe unpaint <what> <folder>
//
// before.txt in that folder remembers what was there the first time, so switching it off really brings it back. Something he has chosen himself since then is never undone.

/* ---------- which colour stands for a picture ---------- */
struct Lab { double l, a, b; };
double Linear(int v) { double c = v / 255.; return c <= .04045 ? c / 12.92 : pow((c + .055) / 1.055, 2.4); }
Lab ToLab(int r, int g, int b) {                                                   // OKLab: equal steps look equally far apart
  static const auto lin = [] { std::array<double, 256> t{}; for (int i = 0; i < 256; i++) t[(size_t)i] = Linear(i); return t; }(); double R = lin[(size_t)r], G = lin[(size_t)g], B = lin[(size_t)b];
  double l = cbrt(.4122214708 * R + .5363325363 * G + .0514459929 * B), m = cbrt(.2119034982 * R + .6806995451 * G + .1073969566 * B), s = cbrt(.0883024619 * R + .2817188376 * G + .6299787005 * B);
  return {.2104542553 * l + .793617785 * m - .0040720468 * s, 1.9779984951 * l - 2.428592205 * m + .4505937099 * s, .0259040371 * l + .7827717662 * m - .808675766 * s};
}
bool FromLab(Lab c, COLORREF* o) {
  double l = pow(c.l + .3963377774 * c.a + .2158037573 * c.b, 3), m = pow(c.l - .1055613458 * c.a - .0638541728 * c.b, 3), s = pow(c.l - .0894841775 * c.a - 1.291485548 * c.b, 3); int v[3]; bool fits = true;
  double x[3]{4.0767416621 * l - 3.3077115913 * m + .2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - .3413193965 * s, -.0041960863 * l - .7034186147 * m + 1.707614701 * s};
  for (int i = 0; i < 3; i++) { if (x[i] < -.0005 || x[i] > 1.0005) fits = false; double q = std::clamp(x[i], 0., 1.); v[i] = (int)lround(255 * (q <= .0031308 ? q * 12.92 : 1.055 * pow(q, 1 / 2.4) - .055)); } *o = RGB(v[0], v[1], v[2]); return fits;
}
COLORREF AccentOf(const BYTE* px, int w, int h) {                                  // the hue that fills most of it, counting vivid parts more. Then made neither too dark nor too pale to sit under text
  constexpr int kBins = 36; double sum[kBins]{}, la[kBins]{}, aa[kBins]{}, ba[kBins]{}, all = 0, A = 0, B = 0; int step = std::max(1, std::min(w / 200, h / 120)), n = 0;
  for (int y = step / 2; y < h; y += step) for (int x = step / 2; x < w; x += step) { const BYTE* p = px + ((size_t)y * w + x) * 4; Lab c = ToLab(p[2], p[1], p[0]); double chroma = hypot(c.a, c.b), seen = std::clamp((c.l - .12) / .25, 0., 1.) * std::clamp((1 - c.l) / .12, 0., 1.), k = pow(chroma, 1.5) * seen; n++; all += chroma * seen; A += c.a * seen; B += c.b * seen;
    int i = (int)((atan2(c.b, c.a) / 6.283185307179586 + 1) * kBins) % kBins; sum[i] += k; la[i] += c.l * k; aa[i] += c.a * k; ba[i] += c.b * k; }
  auto at = [](int i) { return (i + kBins) % kBins; }; int best = 0; double most = -1; for (int i = 0; i < kBins; i++) if (double v = sum[i] + .7 * (sum[at(i - 1)] + sum[at(i + 1)]); v > most) { most = v; best = i; }
  double s = 0, l = 0, a = 0, b = 0; for (int i = best - 1; i <= best + 1; i++) { s += sum[at(i)]; l += la[at(i)]; a += aa[at(i)]; b += ba[at(i)]; }
  bool grey = !n || s <= 0 || all / n < .012; if (grey) { s = std::max(n, 1); l = .55 * s; a = A; b = B; } l /= s; a /= s; b /= s;        // a picture without colour: a quiet grey that leans the way it does
  double c = hypot(a, b), want = grey ? std::min(c, .02) : std::clamp(c * 1.2, .07, .17), turn = atan2(b, a); l = std::clamp(l, .48, .62); COLORREF o = 0; for (; !FromLab({l, want * cos(turn), want * sin(turn)}, &o) && want > .005; want *= .95) {} return o;
}

/* ---------- Windows' side of it ---------- */
struct Colours { DWORD start, accent, automatic; };                                // start: Windows keeps a second one for the Start menu. automatic: Windows picks it from its own desktop picture
const std::wstring kPretend = Env(L"BACKDROP_TEST_PAINT", L"");                    // tests: a folder that plays Windows
constexpr wchar_t kDeskKey[] = L"Control Panel\\Desktop";
struct Pref { DWORD start, accent; }; using GetPref = HRESULT(WINAPI*)(Pref*, bool); using SetPref = HRESULT(WINAPI*)(const Pref*, bool);
FARPROC Ux(int n) { static HMODULE ux = LoadLibraryEx(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); return ux ? GetProcAddress(ux, MAKEINTRESOURCEA(n)) : nullptr; }
std::string TextOf(const std::wstring& f) { std::string s; HANDLE h = CreateFile(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return s; char b[2048]; DWORD n; while (ReadFile(h, b, sizeof b, &n, nullptr) && n) s.append(b, n); CloseHandle(h); return s; }
bool PutText(const std::wstring& f, const std::string& s) { std::wstring t = f + L".new"; HANDLE h = CreateFile(t.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr); if (h == INVALID_HANDLE_VALUE) return false; DWORD n = 0; BOOL ok = WriteFile(h, s.data(), (DWORD)s.size(), &n, nullptr); CloseHandle(h); for (int i = 0; ok && i < 25; i++, Sleep(20)) if (MoveFileEx(t.c_str(), f.c_str(), MOVEFILE_REPLACE_EXISTING)) return true; DeleteFile(t.c_str()); return false; }        // someone may be reading it just now, a virus scanner for example
bool ReadColours(Colours* c) {
  if (!kPretend.empty()) return sscanf_s(TextOf(kPretend + L"\\colour.txt").c_str(), "%lx %lx %lu", &c->start, &c->accent, &c->automatic) == 3;
  auto get = (GetPref)Ux(120); Pref p{}; DWORD known = 0, n = sizeof known; if (!get || FAILED(get(&p, false)) || RegGetValue(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentColorMenu", RRF_RT_REG_DWORD, nullptr, &known, &n) || (known ^ p.accent) & 0xffffff) return false;      // these calls have no names: only used while they answer as expected
  c->start = p.start; c->accent = p.accent; c->automatic = 0; n = sizeof n; RegGetValue(HKEY_CURRENT_USER, kDeskKey, L"AutoColorization", RRF_RT_REG_DWORD, nullptr, &c->automatic, &n); return true;
}
bool WriteColours(const Colours& c) {
  if (!kPretend.empty()) { char b[64]; sprintf_s(b, "%08lx %08lx %lu", c.start, c.accent, c.automatic); return PutText(kPretend + L"\\colour.txt", b); }
  auto set = (SetPref)Ux(122); if (!set) return false; RegSetKeyValue(HKEY_CURRENT_USER, kDeskKey, L"AutoColorization", REG_DWORD, &c.automatic, sizeof c.automatic); Pref p{c.start, c.accent}; return SUCCEEDED(set(&p, true));
}
namespace user = ABI::Windows::System::UserProfile; namespace streams = ABI::Windows::Storage::Streams;
ComPtr<user::ILockScreenStatics> LockScreen() { ComPtr<user::ILockScreenStatics> l; RoGetActivationFactory(Microsoft::WRL::Wrappers::HStringReference(RuntimeClass_Windows_System_UserProfile_LockScreen).Get(), IID_PPV_ARGS(&l)); return l; }
bool LockPicture(const std::wstring& to) {                                         // the one it shows now, into a file
  if (!kPretend.empty()) return CopyFile((kPretend + L"\\lock.jpg").c_str(), to.c_str(), FALSE); auto l = LockScreen(); ComPtr<streams::IRandomAccessStream> s; ComPtr<IStream> in, out; if (!l || FAILED(l->GetImageStream(&s)) || !s || FAILED(CreateStreamOverRandomAccessStream(s.Get(), IID_PPV_ARGS(&in)))) return false;
  STATSTG st{}; if (FAILED(in->Stat(&st, STATFLAG_NONAME)) || !st.cbSize.QuadPart || FAILED(SHCreateStreamOnFileEx(to.c_str(), STGM_CREATE | STGM_WRITE, FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &out))) return false; LARGE_INTEGER zero{}; in->Seek(zero, STREAM_SEEK_SET, nullptr); ULARGE_INTEGER done{}; return SUCCEEDED(in->CopyTo(out.Get(), st.cbSize, nullptr, &done)) && done.QuadPart == st.cbSize.QuadPart;
}
bool SetLock(const std::wstring& f) {
  if (!kPretend.empty()) return CopyFile(f.c_str(), (kPretend + L"\\lock.jpg").c_str(), FALSE); auto l = LockScreen(); ComPtr<streams::IRandomAccessStream> s; ComPtr<ABI::Windows::Foundation::IAsyncAction> go; ComPtr<IAsyncInfo> how; AsyncStatus st = AsyncStatus::Started;
  if (!l || FAILED(CreateRandomAccessStreamOnFile(f.c_str(), 0 /* FileAccessMode_Read */, IID_PPV_ARGS(&s))) || FAILED(l->SetImageStreamAsync(s.Get(), &go)) || FAILED(go.As(&how))) return false; for (int i = 0; i < 500 && SUCCEEDED(how->get_Status(&st)) && st == AsyncStatus::Started; i++) Sleep(20); return st == AsyncStatus::Completed;
}

/* ---------- what was there before ---------- */
struct Before { bool colour = false, lock = false, picture = false; Colours was{}; DWORD ours = 0; };
Before ReadBefore(const std::wstring& dir) { Before b; std::string s = TextOf(dir + L"\\before.txt"); if (size_t a = s.find("colour "); a != std::string::npos) b.colour = sscanf_s(s.c_str() + a, "colour %lx %lx %lu ours %lx", &b.was.start, &b.was.accent, &b.was.automatic, &b.ours) == 4; b.lock = s.find("lock ") != std::string::npos; b.picture = s.find("lock 1") != std::string::npos; return b; }
void KeepBefore(const std::wstring& dir, const Before& b) { char t[128]{}; if (b.colour) sprintf_s(t, "colour %08lx %08lx %lu ours %08lx\n", b.was.start, b.was.accent, b.was.automatic, b.ours); std::string s = t; if (b.lock) s += b.picture ? "lock 1\n" : "lock 0\n"; if (s.empty()) DeleteFile((dir + L"\\before.txt").c_str()); else PutText(dir + L"\\before.txt", s); }

enum { kNoColour = 64, kNoLock = 128 };                                            // added together: what Windows refused
int PaintWindows(int w, int h, const std::wstring& what, const std::wstring& dir) {
  const BYTE* px = (const BYTE*)MapViewOfFile(GetStdHandle(STD_INPUT_HANDLE), FILE_MAP_READ, 0, 0, (SIZE_T)w * h * 4); if (!px) return PX_BAD_FILE; Before b = ReadBefore(dir); int bad = 0;
  if (what.find(L'c') != what.npos) {
    Colours now{}; COLORREF c = AccentOf(px, w, h); if (!ReadColours(&now)) bad |= kNoColour;
    else { if (!b.colour || (now.accent ^ b.ours) & 0xffffff) b.was = now; b.colour = true; b.ours = 0xff000000 | c; KeepBefore(dir, b); if (((now.accent ^ c) & 0xffffff) && !WriteColours({b.ours, b.ours, 0})) bad |= kNoColour; }          // noted first: whatever happens now, there is a way back
  }
  if (what.find(L'l') != what.npos) {
    NEED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&g_wic))); ComPtr<IWICBitmap> m; NEED(g_wic->CreateBitmapFromMemory((UINT)w, (UINT)h, GUID_WICPixelFormat32bppBGR, (UINT)w * 4, (UINT)w * h * 4, (BYTE*)px, &m)); std::wstring f = dir + L"\\lock.jpg"; SaveJpeg(m.Get(), f.c_str(), (UINT)h, .94f);
    if (!b.lock) { b.picture = LockPicture(dir + L"\\before.jpg"); b.lock = true; KeepBefore(dir, b); } if (!SetLock(f)) bad |= kNoLock; DeleteFile(f.c_str());
  }
  return bad;
}
int UnpaintWindows(const std::wstring& what, const std::wstring& dir) {
  Before b = ReadBefore(dir); int bad = 0;
  if (b.colour && what.find(L'c') != what.npos) { Colours now{}; if (!ReadColours(&now) || (!((now.accent ^ b.ours) & 0xffffff) && !WriteColours(b.was))) bad |= kNoColour; b.colour = false; }
  if (b.lock && what.find(L'l') != what.npos) { std::wstring f = dir + L"\\before.jpg"; if (b.picture && !SetLock(f)) bad |= kNoLock; else DeleteFile(f.c_str()); b.lock = false; }
  KeepBefore(dir, b); return bad;
}
