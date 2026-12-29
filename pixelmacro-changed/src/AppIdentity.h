#pragma once

// App version and the repository used by the built-in updater.
#define PM_APP_VERSION_W L"1.8.13"
#define PM_APP_VERSION_ASCII "1.8.13"
#define PM_UPDATE_REPO L"testmann677-droid/Prefire"
#define PM_UPDATE_REPO_ASCII "testmann677-droid/Prefire"

// Build identity. AuroraPrefire.exe is the normal app. Runtime Broker.exe is
// the secret build: no app name in the UI, no custom icon, hidden startup.
// v1.8.0: the normal app is renamed from PixelMacro to AuroraPrefire. The old
// data folders and licence copies are read once as a fallback, so settings and
// keys from PixelMacro keep working.
#ifdef PM_SECRET_BUILD

#define PM_WINDOW_CLASS L"RuntimeBrokerWindow"
#define PM_WINDOW_TITLE L"Runtime Broker"
#define PM_APP_NAME_W L"Runtime Broker"
#define PM_APP_NAME_ASCII "Runtime Broker"
#define PM_APP_TITLE_ASCII "RUNTIME BROKER"
#define PM_BRAND_STR "Runtime Broker"
#define PM_BRAND_TITLE "RUNTIME BROKER"
#define PM_DATA_DIR L"RuntimeBroker"
#define PM_SCANBOX_CLASS L"RuntimeBrokerOverlay"
#define PM_PICKER_BG_CLASS L"RuntimeBrokerPickerBackground"
#define PM_PICKER_LENS_CLASS L"RuntimeBrokerPickerLens"
#define PM_PICKER_TITLE L"Runtime Broker color picker"
#define PM_INVIS_PROP L"RuntimeBrokerInvis"
#define PM_SECRET 1

#else

#define PM_WINDOW_CLASS L"AuroraPrefireWindow"
#define PM_WINDOW_TITLE L"AuroraPrefire"
#define PM_APP_NAME_W L"AuroraPrefire"
#define PM_APP_NAME_ASCII "AuroraPrefire"
#define PM_APP_TITLE_ASCII "AuroraPrefire"
#define PM_BRAND_STR "AuroraPrefire"
#define PM_BRAND_TITLE "AuroraPrefire"
#define PM_DATA_DIR L"AuroraPrefire"
#define PM_SCANBOX_CLASS L"AuroraPrefireScanBox"
#define PM_PICKER_BG_CLASS L"AuroraPrefirePickerBackground"
#define PM_PICKER_LENS_CLASS L"AuroraPrefirePickerLens"
#define PM_PICKER_TITLE L"AuroraPrefire color picker"
#define PM_INVIS_PROP L"AuroraPrefireInvis"
#define PM_SECRET 0

#endif
