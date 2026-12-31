// The few WebView2 interfaces the window uses, written out by hand so that no package is needed to build: ids and the order of
// the methods are fixed by Microsoft. Methods named _a_n are not used here and only keep their
// place; each name is its own, because a name used again in a derived interface would take the first one's place instead.
#pragma once
#include <windows.h>
#include <eventtoken.h>
#include <unknwn.h>

struct COREWEBVIEW2_COLOR { BYTE A, R, G, B; };
struct ICoreWebView2Environment;
struct ICoreWebView2Controller;
struct ICoreWebView2Controller2;
struct ICoreWebView2;
struct ICoreWebView2_2;
struct ICoreWebView2_3;
struct ICoreWebView2Settings;
struct ICoreWebView2Settings2;
struct ICoreWebView2Settings3;
struct ICoreWebView2Settings4;
struct ICoreWebView2Settings5;
struct ICoreWebView2Settings6;
struct ICoreWebView2Settings7;
struct ICoreWebView2Settings8;
struct ICoreWebView2Settings9;
struct ICoreWebView2WebMessageReceivedEventArgs;
struct ICoreWebView2WebMessageReceivedEventArgs2;
struct ICoreWebView2ObjectCollectionView;
struct ICoreWebView2File;
struct ICoreWebView2NewWindowRequestedEventArgs;
struct ICoreWebView2NavigationStartingEventArgs;
struct ICoreWebView2ProcessFailedEventArgs;
struct ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler;
struct ICoreWebView2CreateCoreWebView2ControllerCompletedHandler;
struct ICoreWebView2WebMessageReceivedEventHandler;
struct ICoreWebView2ProcessFailedEventHandler;
struct ICoreWebView2NavigationStartingEventHandler;
struct ICoreWebView2NewWindowRequestedEventHandler;
struct ICoreWebView2NavigationCompletedEventHandler;

struct __declspec(uuid("b96d755e-0319-4e92-a296-23436f46a1fc")) __declspec(novtable) ICoreWebView2Environment : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE CreateCoreWebView2Controller(HWND parent, ICoreWebView2CreateCoreWebView2ControllerCompletedHandler* done) = 0;
  virtual void STDMETHODCALLTYPE _0_1() = 0; virtual void STDMETHODCALLTYPE _0_2() = 0; virtual void STDMETHODCALLTYPE _0_3() = 0;
  virtual void STDMETHODCALLTYPE _0_4() = 0;
};
struct __declspec(uuid("4d00c0d1-9434-4eb6-8078-8697a560334f")) __declspec(novtable) ICoreWebView2Controller : IUnknown {
  virtual void STDMETHODCALLTYPE _1_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsVisible(BOOL on) = 0; virtual void STDMETHODCALLTYPE _1_2() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_Bounds(RECT r) = 0; virtual void STDMETHODCALLTYPE _1_4() = 0; virtual void STDMETHODCALLTYPE _1_5() = 0;
  virtual void STDMETHODCALLTYPE _1_6() = 0; virtual void STDMETHODCALLTYPE _1_7() = 0; virtual void STDMETHODCALLTYPE _1_8() = 0;
  virtual HRESULT STDMETHODCALLTYPE MoveFocus(int why) = 0; virtual void STDMETHODCALLTYPE _1_10() = 0; virtual void STDMETHODCALLTYPE _1_11() = 0;
  virtual void STDMETHODCALLTYPE _1_12() = 0; virtual void STDMETHODCALLTYPE _1_13() = 0; virtual void STDMETHODCALLTYPE _1_14() = 0;
  virtual void STDMETHODCALLTYPE _1_15() = 0; virtual void STDMETHODCALLTYPE _1_16() = 0; virtual void STDMETHODCALLTYPE _1_17() = 0;
  virtual void STDMETHODCALLTYPE _1_18() = 0; virtual void STDMETHODCALLTYPE _1_19() = 0; virtual HRESULT STDMETHODCALLTYPE NotifyParentWindowPositionChanged() = 0;
  virtual HRESULT STDMETHODCALLTYPE Close() = 0; virtual HRESULT STDMETHODCALLTYPE get_CoreWebView2(ICoreWebView2** out) = 0;
};
struct __declspec(uuid("c979903e-d4ca-4228-92eb-47ee3fa96eab")) __declspec(novtable) ICoreWebView2Controller2 : ICoreWebView2Controller {
  virtual void STDMETHODCALLTYPE _2_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_DefaultBackgroundColor(COREWEBVIEW2_COLOR c) = 0;
};
struct __declspec(uuid("76eceacb-0462-4d94-ac83-423a6793775e")) __declspec(novtable) ICoreWebView2 : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_Settings(ICoreWebView2Settings** out) = 0; virtual void STDMETHODCALLTYPE _3_1() = 0;
  virtual HRESULT STDMETHODCALLTYPE Navigate(PCWSTR uri) = 0; virtual void STDMETHODCALLTYPE _3_3() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_NavigationStarting(ICoreWebView2NavigationStartingEventHandler* h, EventRegistrationToken* t) = 0;
  virtual void STDMETHODCALLTYPE _3_5() = 0; virtual void STDMETHODCALLTYPE _3_6() = 0; virtual void STDMETHODCALLTYPE _3_7() = 0;
  virtual void STDMETHODCALLTYPE _3_8() = 0; virtual void STDMETHODCALLTYPE _3_9() = 0; virtual void STDMETHODCALLTYPE _3_10() = 0;
  virtual void STDMETHODCALLTYPE _3_11() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_NavigationCompleted(ICoreWebView2NavigationCompletedEventHandler* h, EventRegistrationToken* t) = 0;
  virtual void STDMETHODCALLTYPE _3_13() = 0; virtual void STDMETHODCALLTYPE _3_14() = 0; virtual void STDMETHODCALLTYPE _3_15() = 0;
  virtual void STDMETHODCALLTYPE _3_16() = 0; virtual void STDMETHODCALLTYPE _3_17() = 0; virtual void STDMETHODCALLTYPE _3_18() = 0;
  virtual void STDMETHODCALLTYPE _3_19() = 0; virtual void STDMETHODCALLTYPE _3_20() = 0; virtual void STDMETHODCALLTYPE _3_21() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_ProcessFailed(ICoreWebView2ProcessFailedEventHandler* h, EventRegistrationToken* t) = 0;
  virtual void STDMETHODCALLTYPE _3_23() = 0; virtual void STDMETHODCALLTYPE _3_24() = 0; virtual void STDMETHODCALLTYPE _3_25() = 0;
  virtual void STDMETHODCALLTYPE _3_26() = 0; virtual void STDMETHODCALLTYPE _3_27() = 0; virtual HRESULT STDMETHODCALLTYPE Reload() = 0;
  virtual HRESULT STDMETHODCALLTYPE PostWebMessageAsJson(PCWSTR json) = 0; virtual void STDMETHODCALLTYPE _3_30() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_WebMessageReceived(ICoreWebView2WebMessageReceivedEventHandler* h, EventRegistrationToken* t) = 0;
  virtual void STDMETHODCALLTYPE _3_32() = 0; virtual void STDMETHODCALLTYPE _3_33() = 0; virtual void STDMETHODCALLTYPE _3_34() = 0;
  virtual void STDMETHODCALLTYPE _3_35() = 0; virtual void STDMETHODCALLTYPE _3_36() = 0; virtual void STDMETHODCALLTYPE _3_37() = 0;
  virtual void STDMETHODCALLTYPE _3_38() = 0; virtual void STDMETHODCALLTYPE _3_39() = 0; virtual void STDMETHODCALLTYPE _3_40() = 0;
  virtual HRESULT STDMETHODCALLTYPE add_NewWindowRequested(ICoreWebView2NewWindowRequestedEventHandler* h, EventRegistrationToken* t) = 0;
  virtual void STDMETHODCALLTYPE _3_42() = 0; virtual void STDMETHODCALLTYPE _3_43() = 0; virtual void STDMETHODCALLTYPE _3_44() = 0;
  virtual void STDMETHODCALLTYPE _3_45() = 0; virtual void STDMETHODCALLTYPE _3_46() = 0; virtual void STDMETHODCALLTYPE _3_47() = 0;
  virtual void STDMETHODCALLTYPE _3_48() = 0; virtual void STDMETHODCALLTYPE _3_49() = 0; virtual void STDMETHODCALLTYPE _3_50() = 0;
  virtual void STDMETHODCALLTYPE _3_51() = 0; virtual void STDMETHODCALLTYPE _3_52() = 0; virtual void STDMETHODCALLTYPE _3_53() = 0;
  virtual void STDMETHODCALLTYPE _3_54() = 0; virtual void STDMETHODCALLTYPE _3_55() = 0; virtual void STDMETHODCALLTYPE _3_56() = 0;
  virtual void STDMETHODCALLTYPE _3_57() = 0;
};
struct __declspec(uuid("9e8f0cf8-e670-4b5e-b2bc-73e061e3184c")) __declspec(novtable) ICoreWebView2_2 : ICoreWebView2 {
  virtual void STDMETHODCALLTYPE _4_0() = 0; virtual void STDMETHODCALLTYPE _4_1() = 0; virtual void STDMETHODCALLTYPE _4_2() = 0;
  virtual void STDMETHODCALLTYPE _4_3() = 0; virtual void STDMETHODCALLTYPE _4_4() = 0; virtual void STDMETHODCALLTYPE _4_5() = 0;
  virtual void STDMETHODCALLTYPE _4_6() = 0;
};
struct __declspec(uuid("a0d6df20-3b92-416d-aa0c-437a9c727857")) __declspec(novtable) ICoreWebView2_3 : ICoreWebView2_2 {
  virtual void STDMETHODCALLTYPE _5_0() = 0; virtual void STDMETHODCALLTYPE _5_1() = 0; virtual void STDMETHODCALLTYPE _5_2() = 0;
  virtual HRESULT STDMETHODCALLTYPE SetVirtualHostNameToFolderMapping(PCWSTR host, PCWSTR folder, int access) = 0; virtual void STDMETHODCALLTYPE _5_4() = 0;
};
struct __declspec(uuid("e562e4f0-d7fa-43ac-8d71-c05150499f00")) __declspec(novtable) ICoreWebView2Settings : IUnknown {
  virtual void STDMETHODCALLTYPE _6_0() = 0; virtual void STDMETHODCALLTYPE _6_1() = 0; virtual void STDMETHODCALLTYPE _6_2() = 0;
  virtual void STDMETHODCALLTYPE _6_3() = 0; virtual void STDMETHODCALLTYPE _6_4() = 0; virtual HRESULT STDMETHODCALLTYPE put_AreDefaultScriptDialogsEnabled(BOOL on) = 0;
  virtual void STDMETHODCALLTYPE _6_6() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsStatusBarEnabled(BOOL on) = 0; virtual void STDMETHODCALLTYPE _6_8() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_AreDevToolsEnabled(BOOL on) = 0; virtual void STDMETHODCALLTYPE _6_10() = 0; virtual void STDMETHODCALLTYPE _6_11() = 0;
  virtual void STDMETHODCALLTYPE _6_12() = 0; virtual HRESULT STDMETHODCALLTYPE put_AreHostObjectsAllowed(BOOL on) = 0; virtual void STDMETHODCALLTYPE _6_14() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_IsZoomControlEnabled(BOOL on) = 0; virtual void STDMETHODCALLTYPE _6_16() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_IsBuiltInErrorPageEnabled(BOOL on) = 0;
};
struct __declspec(uuid("ee9a0f68-f46c-4e32-ac23-ef8cac224d2a")) __declspec(novtable) ICoreWebView2Settings2 : ICoreWebView2Settings {
  virtual void STDMETHODCALLTYPE _7_0() = 0; virtual void STDMETHODCALLTYPE _7_1() = 0;
};
struct __declspec(uuid("fdb5ab74-af33-4854-84f0-0a631deb5eba")) __declspec(novtable) ICoreWebView2Settings3 : ICoreWebView2Settings2 {
  virtual void STDMETHODCALLTYPE _8_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_AreBrowserAcceleratorKeysEnabled(BOOL on) = 0;
};
struct __declspec(uuid("cb56846c-4168-4d53-b04f-03b6d6796ff2")) __declspec(novtable) ICoreWebView2Settings4 : ICoreWebView2Settings3 {
  virtual void STDMETHODCALLTYPE _9_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsPasswordAutosaveEnabled(BOOL on) = 0; virtual void STDMETHODCALLTYPE _9_2() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_IsGeneralAutofillEnabled(BOOL on) = 0;
};
struct __declspec(uuid("183e7052-1d03-43a0-ab99-98e043b66b39")) __declspec(novtable) ICoreWebView2Settings5 : ICoreWebView2Settings4 {
  virtual void STDMETHODCALLTYPE _10_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsPinchZoomEnabled(BOOL on) = 0;
};
struct __declspec(uuid("11cb3acd-9bc8-43b8-83bf-f40753714f87")) __declspec(novtable) ICoreWebView2Settings6 : ICoreWebView2Settings5 {
  virtual void STDMETHODCALLTYPE _11_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsSwipeNavigationEnabled(BOOL on) = 0;
};
struct __declspec(uuid("488dc902-35ef-42d2-bc7d-94b65c4bc49c")) __declspec(novtable) ICoreWebView2Settings7 : ICoreWebView2Settings6 {
  virtual void STDMETHODCALLTYPE _12_0() = 0; virtual void STDMETHODCALLTYPE _12_1() = 0;
};
struct __declspec(uuid("9e6b0e8f-86ad-4e81-8147-a9b5edb68650")) __declspec(novtable) ICoreWebView2Settings8 : ICoreWebView2Settings7 {
  virtual void STDMETHODCALLTYPE _13_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsReputationCheckingRequired(BOOL on) = 0;
};
struct __declspec(uuid("0528a73b-e92d-49f4-927a-e547dddaa37d")) __declspec(novtable) ICoreWebView2Settings9 : ICoreWebView2Settings8 {
  virtual void STDMETHODCALLTYPE _14_0() = 0; virtual HRESULT STDMETHODCALLTYPE put_IsNonClientRegionSupportEnabled(BOOL on) = 0;
};
struct __declspec(uuid("0f99a40c-e962-4207-9e92-e3d542eff849")) __declspec(novtable) ICoreWebView2WebMessageReceivedEventArgs : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_Source(PWSTR* out) = 0; virtual void STDMETHODCALLTYPE _15_1() = 0;
  virtual HRESULT STDMETHODCALLTYPE TryGetWebMessageAsString(PWSTR* out) = 0;
};
struct __declspec(uuid("06fc7ab7-c90c-4297-9389-33ca01cf6d5e")) __declspec(novtable) ICoreWebView2WebMessageReceivedEventArgs2 : ICoreWebView2WebMessageReceivedEventArgs {
  virtual HRESULT STDMETHODCALLTYPE get_AdditionalObjects(ICoreWebView2ObjectCollectionView** out) = 0;
};
struct __declspec(uuid("0f36fd87-4f69-4415-98da-888f89fb9a33")) __declspec(novtable) ICoreWebView2ObjectCollectionView : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_Count(UINT32* n) = 0; virtual HRESULT STDMETHODCALLTYPE GetValueAtIndex(UINT32 i, IUnknown** out) = 0;
};
struct __declspec(uuid("f2c19559-6bc1-4583-a757-90021be9afec")) __declspec(novtable) ICoreWebView2File : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_Path(PWSTR* out) = 0;
};
struct __declspec(uuid("34acb11c-fc37-4418-9132-f9c21d1eafb9")) __declspec(novtable) ICoreWebView2NewWindowRequestedEventArgs : IUnknown {
  virtual void STDMETHODCALLTYPE _19_0() = 0; virtual void STDMETHODCALLTYPE _19_1() = 0; virtual void STDMETHODCALLTYPE _19_2() = 0;
  virtual HRESULT STDMETHODCALLTYPE put_Handled(BOOL on) = 0; virtual void STDMETHODCALLTYPE _19_4() = 0; virtual void STDMETHODCALLTYPE _19_5() = 0;
  virtual void STDMETHODCALLTYPE _19_6() = 0; virtual void STDMETHODCALLTYPE _19_7() = 0;
};
struct __declspec(uuid("5b495469-e119-438a-9b18-7604f25f2e49")) __declspec(novtable) ICoreWebView2NavigationStartingEventArgs : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_uri(PWSTR* out) = 0; virtual void STDMETHODCALLTYPE _20_1() = 0; virtual void STDMETHODCALLTYPE _20_2() = 0;
  virtual void STDMETHODCALLTYPE _20_3() = 0; virtual void STDMETHODCALLTYPE _20_4() = 0; virtual HRESULT STDMETHODCALLTYPE put_Cancel(BOOL on) = 0;
  virtual void STDMETHODCALLTYPE _20_6() = 0;
};
struct __declspec(uuid("8155a9a4-1474-4a86-8cae-151b0fa6b8ca")) __declspec(novtable) ICoreWebView2ProcessFailedEventArgs : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE get_ProcessFailedKind(int* kind) = 0;
};
struct __declspec(uuid("4e8a3389-c9d8-4bd2-b6b5-124fee6cc14d")) __declspec(novtable) ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Environment* env) = 0;
};
struct __declspec(uuid("6c4819f3-c9b7-4260-8127-c9f5bde7f68c")) __declspec(novtable) ICoreWebView2CreateCoreWebView2ControllerCompletedHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(HRESULT hr, ICoreWebView2Controller* c) = 0;
};
struct __declspec(uuid("57213f19-00e6-49fa-8e07-898ea01ecbd2")) __declspec(novtable) ICoreWebView2WebMessageReceivedEventHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* w, ICoreWebView2WebMessageReceivedEventArgs* a) = 0;
};
struct __declspec(uuid("79e0aea4-990b-42d9-aa1d-0fcc2e5bc7f1")) __declspec(novtable) ICoreWebView2ProcessFailedEventHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* w, ICoreWebView2ProcessFailedEventArgs* a) = 0;
};
struct __declspec(uuid("9adbe429-f36d-432b-9ddc-f8881fbd76e3")) __declspec(novtable) ICoreWebView2NavigationStartingEventHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* w, ICoreWebView2NavigationStartingEventArgs* a) = 0;
};
struct __declspec(uuid("d4c185fe-c81c-4989-97af-2d3fa7ab5651")) __declspec(novtable) ICoreWebView2NewWindowRequestedEventHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* w, ICoreWebView2NewWindowRequestedEventArgs* a) = 0;
};
struct __declspec(uuid("d33a35bf-1c49-4f98-93ab-006e0533fe1c")) __declspec(novtable) ICoreWebView2NavigationCompletedEventHandler : IUnknown {
  virtual HRESULT STDMETHODCALLTYPE Invoke(ICoreWebView2* w, IUnknown* a) = 0;
};

// from WebView2Loader.dll
using CreateWebView2 = HRESULT(STDAPICALLTYPE*)(PCWSTR browserFolder, PCWSTR userFolder, IUnknown* options, ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler* done);
