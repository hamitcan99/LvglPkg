
#include "LvglLibCommon.h"

#include <Library/LvglLib.h>
#include <Library/LvglUiConfigLib.h>
#include <Library/LvglThemeLib.h>

extern UINT8  mExitBtnYes;

//
// Read the persisted UI scale selection. Returns LVGL_UI_SCALE_DEFAULT (Auto) if
// the variable is absent, malformed, or holds an unknown value.
//
// The variable is only consumed at display-creation time, which happens once a
// GOP is available (BDS). Variable services are up well before that, so the
// value is always readable when it matters.
//
STATIC
UINT8
LvglGetUiScale (
  VOID
  )
{
  LVGL_UI_CONFIG_VARSTORE_DATA  Config;

  LvglUiConfigLoad (&Config);
  return Config.UiScale;
}

// mTickSupport stays FALSE permanently (tick_get_cb / UefiLvglTickInit removed).
// Kept because LvglDisplayEngineDxe/LvglFormRenderer.c references it via extern.
BOOLEAN  mTickSupport = FALSE;
STATIC BOOLEAN  mUefiLvglInitDone = FALSE;

#if LV_USE_LOG
static void efi_lv_log_print(lv_log_level_t level, const char * buf)
{
    static const int priority[LV_LOG_LEVEL_NUM] = {
        DEBUG_VERBOSE|DEBUG_INFO|DEBUG_WARN|DEBUG_ERROR, DEBUG_INFO, DEBUG_WARN, DEBUG_ERROR, DEBUG_INFO
    };

    DebugPrint (priority[level], "[LVGL] %a\n", buf);
}
#endif


EFI_STATUS
EFIAPI
UefiLvglInit (
  VOID
  )
{
  EFI_HANDLE                         GopHandle;
  lv_display_t                       *Display;
  UINT8                              UiScale;
  int32_t                            HorRes;
  int32_t                            VerRes;

  if (mUefiLvglInitDone) {
    return EFI_SUCCESS;
  }

  // lv_uefi_init must be called before lv_init() so the LVGL UEFI backend
  // (lv_uefi_platform_init, invoked from lv_init) finds valid EFI globals.
  lv_uefi_init (gImageHandle, gST);

  lv_init();

#if LV_USE_LOG
  lv_log_register_print_cb (efi_lv_log_print);
#endif

  // Use LVGL's built-in UEFI display driver. lv_uefi_display_get_any()
  // returns the first handle with EFI_GRAPHICS_OUTPUT_PROTOCOL installed.
  GopHandle = lv_uefi_display_get_any ();
  if (GopHandle == NULL) {
    lv_deinit ();
    return EFI_UNSUPPORTED;
  }

  Display = lv_uefi_display_create (GopHandle);

  if (Display == NULL) {
    lv_deinit ();
    return EFI_UNSUPPORTED;
  }

  //
  // Always render at the physical framebuffer resolution. UiScale selects
  // larger fonts and layout metrics via LvglThemeLib (see LvglTheme.h).
  // This must precede lv_port_indev_init(), which scales the cursor.
  //
  HorRes  = lv_display_get_horizontal_resolution (Display);
  VerRes  = lv_display_get_vertical_resolution (Display);
  UiScale = LvglThemeResolveUiScale (LvglGetUiScale (), (UINT32)HorRes, (UINT32)VerRes);
  LvglThemeInitFromUiScale (UiScale);

  //
  // Scale the LVGL default theme to match. It was built at LV_DPI_DEF when the
  // display was created, and setting the DPI alone does not rebuild it.
  //
  lv_display_set_dpi (Display, (int32_t)LvglThemePx (LV_DPI_DEF));
  lv_theme_default_init (
    Display,
    lv_palette_main (LV_PALETTE_BLUE),
    lv_palette_main (LV_PALETTE_RED),
    LV_THEME_DEFAULT_DARK,
    LV_FONT_DEFAULT
    );

  DEBUG ((
    DEBUG_INFO,
    "LvglLib: %dx%d, UI scale %u, DPI %d\n",
    HorRes,
    VerRes,
    UiScale,
    lv_display_get_dpi (Display)
    ));

  lv_port_indev_init(Display);

  mUefiLvglInitDone = TRUE;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UefiLvglDeinit (
  VOID
  )
{

  if (!mUefiLvglInitDone) {
    return EFI_SUCCESS;
  }

  LvglUefiEscExitUnregister ();

  lv_deinit();

  lv_port_indev_close();

  gST->ConOut->ClearScreen (gST->ConOut);
  gST->ConOut->SetCursorPosition (gST->ConOut, 0, 0);
  gST->ConOut->EnableCursor (gST->ConOut, TRUE);

  mUefiLvglInitDone = FALSE;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UefiLvglAppRegister (
  IN EFI_LVGL_APP_FUNCTION AppRegister
  )
{
  if (!mUefiLvglInitDone) {
    if (UefiLvglInit() != EFI_SUCCESS) {
      return EFI_UNSUPPORTED;
    }
  }

  if (AppRegister != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    gST->ConOut->EnableCursor (gST->ConOut, FALSE);

    // call user GUI APP
    AppRegister();

    LvglUefiEscExitRegister ();

    while (1) {
      if (mExitBtnYes == EXIT_BTN_YES) {
        break;
      }

      lv_timer_handler();

      gBS->Stall (10 * 1000);
      if (!mTickSupport) {
        lv_tick_inc(10);
      }
    }
  } else {
    UefiLvglDeinit();
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}


EFI_STATUS
EFIAPI
LvglLibConstructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{

  UefiLvglInit ();

  return EFI_SUCCESS;
}


EFI_STATUS
EFIAPI
LvglLibDestructor (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{

  UefiLvglDeinit();

  return EFI_SUCCESS;
}
