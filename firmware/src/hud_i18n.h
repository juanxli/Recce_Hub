#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <atomic>
#include "hud_logic_pure.h"

#ifdef ARDUINO
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#endif

enum UiLang : uint8_t {
    LANG_EN = 0,
    LANG_ES = 1,
    LANG_COUNT = 2
};

// X-Macro single source of truth: (ID, KEY, EN_TEXT, ES_TEXT)
#define HUD_I18N_LIST(X) \
  X(STR_TAB_STAGES,          "tab_stages",          "STAGES",                         "TRAMOS") \
  X(STR_TAB_SETUP,           "tab_setup",           "SETUP",                          "AJUSTES") \
  X(STR_TAB_DEBUG,           "tab_debug",           "DEBUG",                          "PRUEBAS") \
  X(STR_EXIT,                "exit",                "EXIT",                           "SALIR") \
  X(STR_CLOSE,               "close",               "CLOSE",                          "CERRAR") \
  X(STR_CANCEL,              "cancel",              "CANCEL",                         "CANCELAR") \
  X(STR_REDO,                "redo",                "REDO",                           "REHACER") \
  X(STR_SAVE_DONE,           "save_done",           "SAVE & DONE",                    "GUARDAR") \
  X(STR_CLEAR,               "clear",               "CLEAR",                          "BORRAR") \
  X(STR_CONFIRM,             "confirm",             "CONFIRM",                        "CONFIRMAR") \
  X(STR_MENU,                "menu",                "MENU",                           "MENÚ") \
  X(STR_VIEW_NEXT,           "view_next",           "VIEW >>",                        "VISTA >>") \
  X(STR_BACK,                "back",                "BACK",                           "ATRÁS") \
  X(STR_FREE_DASH_BADGE,     "free_dash_badge",     "FREE DASH",                      "TABLERO") \
  X(STR_FREE_TRACK_CARD,     "free_track_card",     "0. FREE TRACK",                  "0. CIRCUITO LIBRE") \
  X(STR_FREE_DASH_CARD,      "free_dash_card",      "0. FREE MODE (DASH)",            "0. MODO TABLERO") \
  X(STR_FREE_STAGE_CARD,     "free_stage_card",     "0. FREE STAGE",                  "0. TRAMO LIBRE") \
  X(STR_DASHBOARD_TAG,       "dashboard_tag",       "DASHBOARD",                      "TABLERO") \
  X(STR_SP_READY,            "sp_ready",            "S+F READY",                      "S+M LISTO") \
  X(STR_SF_LOCKED,           "sf_locked",           "S/F LOCKED",                     "META FIJA") \
  X(STR_START_LOCKED,        "start_locked",        "START LOCKED",                   "SALIDA FIJA") \
  X(STR_FINISH_ONLY,         "finish_only",         "FINISH ONLY",                    "SOLO META") \
  X(STR_NO_GPS_FLAGS,        "no_gps_flags",        "NO GPS FLAGS",                   "SIN BALIZAS") \
  X(STR_TYPE_TRACK,          "type_track",          "TRACK",                          "PISTA") \
  X(STR_TYPE_DASH,           "type_dash",           "DASH",                           "CUADRO") \
  X(STR_TYPE_DRAG,           "type_drag",           "DRAG",                           "DRAG") \
  X(STR_TYPE_STAGE,          "type_stage",          "STAGE",                          "TRAMO") \
  X(STR_DASH_META,           "dash_meta",           "NORMAL DASHBOARD · GEARS + SHIFT LIGHTS + SPEED", "CUADRO NORMAL · MARCHA + LEDS + VELOCIDAD") \
  X(STR_SEP_ST_FIN,          "sep_st_fin",          "SEP ST+FIN",                     "SAL+META SEP") \
  X(STR_SF_LOOP,             "sf_loop",             "S/F LOOP",                       "CIRCUITO S/M") \
  X(STR_GATES_SEP,           "gates_sep",           "GATES: SEP ST+FIN",              "PUERTAS: SAL+MET") \
  X(STR_GATES_SF,            "gates_sf",            "GATES: UNIFIED S/F",             "PUERTA: ÚNICA S/M") \
  X(STR_OPEN_HUD,            "open_hud",            "OPEN HUD >",                     "VER HUD >") \
  X(STR_USE_FREE,            "use_free",            "USE FREE >",                     "USAR LIBRE >") \
  X(STR_FREE_WORKFLOW,       "free_workflow",       "WORKFLOW: PICK MODE + GATES -> SET GPS POINTS -> RUN", "FLUJO: ELIGE MODO -> FIJA PUERTAS GPS -> CORRE") \
  X(STR_F1_5_LIGHTS,         "f1_5_lights",         "F1 5 LIGHTS",                    "5 LUCES F1") \
  X(STR_STAGE_TREE,          "stage_tree",          "STAGE TREE",                     "ARMAR ÁRBOL") \
  X(STR_WRC_5S_START,        "wrc_5s_start",        "WRC 5s START",                   "SALIDA WRC 5s") \
  X(STR_DRAG_VIEW,           "drag_view",           "DRAG VIEW >>",                   "VISTA DRAG >>") \
  X(STR_CLR_SF,              "clr_sf",              "CLR S/F*",                       "BORR S/M*") \
  X(STR_LOCK_SF,             "lock_sf",             "LOCK S/F",                       "FIJAR S/M") \
  X(STR_CLR_START,           "clr_start",           "CLR START*",                     "BORR SAL*") \
  X(STR_SET_START,           "set_start",           "SET START",                      "FIJAR SAL") \
  X(STR_CLR_FIN,             "clr_fin",             "CLR FINISH*",                    "BORR MET*") \
  X(STR_SEP_FIN,             "sep_fin",             "SEP FINISH",                     "SEP. META") \
  X(STR_SET_FIN,             "set_fin",             "SET FINISH",                     "FIJAR META") \
  X(STR_F1_TITLE,            "f1_title",            "F1 5 LIGHTS START",              "SALIDA 5 LUCES F1") \
  X(STR_WRC_TITLE,           "wrc_title",           "WRC STAGE COUNTDOWN",            "CUENTA ATRÁS WRC") \
  X(STR_HOLD_LIGHTS_OUT,     "hold_lights_out",     "HOLD FOR LIGHTS OUT!",           "¡ESPERA APAGADO!") \
  X(STR_LIGHTS_ARMING,       "lights_arming",       "LIGHTS ARMING...",               "ENCENDIENDO LUCES...") \
  X(STR_GPS_FLAGS_ARMED,     "gps_flags_armed",     "GPS FLAGS ARMED",                "BALIZAS GPS LISTAS") \
  X(STR_WRC_SUB,             "wrc_sub",             "WRC 5s START PROCEDURE",         "SALIDA WRC 5 SEG.") \
  X(STR_LAUNCH_NOW,          "launch_now",          "LAUNCH NOW",                     "SALIR YA") \
  X(STR_ABORT_COUNTDOWN,     "abort_countdown",     "ABORT COUNTDOWN",                "ABORTAR SALIDA") \
  X(STR_GEAR,                "gear",                "GEAR",                           "MARCHA") \
  X(STR_PWR_KW,              "pwr_kw",              "PWR kW",                         "POT kW") \
  X(STR_SPEED,               "speed",               "SPEED",                          "VELOCIDAD") \
  X(STR_SHIFT_BANG,          "shift_bang",          "SHIFT!",                         "¡CAMBIO!") \
  X(STR_SHIFT_MAIN,          "shift_main",          "SHIFT",                          "CAMBIO") \
  X(STR_LAP_TIME,            "lap_time",            "LAP TIME",                       "TIEMPO VTA") \
  X(STR_CHRONO,              "chrono",              "CHRONO",                         "CRONO") \
  X(STR_COOL,                "cool",                "COOL",                           "FRÍA") \
  X(STR_HOT,                 "hot",                 "HOT",                            "RÁP.") \
  X(STR_FOUL,                "foul",                "FOUL",                           "NULA") \
  X(STR_FREE,                "free",                "FREE",                           "LIBRE") \
  X(STR_IDLE,                "idle",                "IDLE",                           "REPOSO") \
  X(STR_RED_LIGHT_FOUL,      "red_light_foul",      "RED LIGHT FOUL",                 "SALIDA NULA (ROJA)") \
  X(STR_SECTOR,              "sector",              "SECTOR",                         "SECTOR") \
  X(STR_TO_NEXT,             "to_next",             "TO NEXT",                        "AL SIG.") \
  X(STR_TO_NEXT_CORNER,      "to_next_corner",      "TO NEXT CORNER",                 "PRÓX. CURVA") \
  X(STR_NEXT,                "next",                "NEXT",                           "SIG.") \
  X(STR_FREE_MODE,           "free_mode",           "FREE MODE",                      "MODO LIBRE") \
  X(STR_FREE_DRAG,           "free_drag",           "FREE DRAG",                      "DRAG LIBRE") \
  X(STR_FREE_GPS_ET,         "free_gps_et",         "FREE GPS ET",                    "ET GPS LIBRE") \
  X(STR_FREE_14_ET,          "free_14_et",          "FREE 1/4 ET",                    "ET 1/4 LIBRE") \
  X(STR_HALF_MI_ET,          "half_mi_et",          "1/2 MILE ET",                    "ET 1/2 MILLA") \
  X(STR_QTR_MI_ET,           "qtr_mi_et",           "1/4 MILE ET",                    "ET 1/4 MILLA") \
  X(STR_MILE_TRAP_LBL,       "mile_trap_lbl",       "1/8 MILE / TRAP",                "1/8 MILLA / TRAMPA") \
  X(STR_STAGE_TREE_BTN,      "stage_tree_btn",      "STAGE TREE (TAP / BTN 2)",       "ARMAR ÁRBOL (TOCA / B2)") \
  X(STR_PASS_RUNNING,        "pass_running",        "PASS RUNNING · BTN 3 ABORT",     "EN CURSO · BTN 3 ABORTA") \
  X(STR_G_FORCE_HDR,         "g_force_hdr",         "G-FORCE · BMI088",               "FUERZA G · BMI088") \
  X(STR_YAW_RATE,            "yaw_rate",            "YAW RATE",                       "GUIÑADA") \
  X(STR_DRIVE_G,             "drive_g",             "DRIVE G",                        "TRAC. G") \
  X(STR_EV_BRAKE,            "ev_brake",            "EV BRAKE",                       "FRENO EV") \
  X(STR_COAST_G,             "coast_g",             "COAST G",                        "INERCIA") \
  X(STR_ACCEL_G,             "accel_g",             "ACCEL G",                        "ACEL. G") \
  X(STR_BRAKE_G,             "brake_g",             "BRAKE G",                        "FRENO G") \
  X(STR_LEFT_G,              "left_g",              "< LEFT G",                       "< IZQ. G") \
  X(STR_RIGHT_G,             "right_g",             "RIGHT G >",                      "DER. G >") \
  X(STR_LAT_G,               "lat_g",               "LAT G",                          "LAT. G") \
  X(STR_LEFT_15G,            "left_15g",            "1.5G LEFT",                      "1.5G IZQ.") \
  X(STR_RIGHT_15G,           "right_15g",           "RIGHT 1.5G",                     "DER. 1.5G") \
  X(STR_MAX_BRK,             "max_brk",             "MAX BRK",                        "MÁX FRN") \
  X(STR_MAX_LAT,             "max_lat",             "MAX LAT",                        "MÁX LAT") \
  X(STR_MAX_ACC,             "max_acc",             "MAX ACC",                        "MÁX ACL") \
  X(STR_PEAK_G,              "peak_g",              "PEAK G",                         "PICO G") \
  X(STR_EV_POWERTRAIN_HDR,   "ev_powertrain_hdr",   "EV POWERTRAIN · BMS",            "PROPULSIÓN EV · BMS") \
  X(STR_CAR_SENSORS_HDR,     "car_sensors_hdr",     "CAR SENSORS · OBD-II",           "SENSORES · OBD-II") \
  X(STR_NOMINAL_OK,          "nominal_ok",          "NOMINAL · OK",                   "ÓPTIMO · OK") \
  X(STR_BENCH_READY,         "bench_ready",         "BENCH READY",                    "BANCO LISTO") \
  X(STR_NO_ECU_LINK,         "no_ecu_link",         "NO ECU LINK",                    "SIN ECU") \
  X(STR_EV_POWERTRAIN,       "ev_powertrain",       "EV POWERTRAIN",                  "PROPULSIÓN EV") \
  X(STR_ENGINE_VITALS,       "engine_vitals",       "ENGINE VITALS",                  "MOTOR Y FLUÍDOS") \
  X(STR_LIVE,                "live",                "LIVE",                           "VIVO") \
  X(STR_WAIT,                "wait",                "WAIT",                           "ESPERA") \
  X(STR_COOLANT_ECT,         "coolant_ect",         "COOLANT / ECT",                  "REFRIG. / ECT") \
  X(STR_BOOST_12V,           "boost_12v",           "BOOST / 12V",                    "TURBO / 12V") \
  X(STR_CHASSIS_TIRES,       "chassis_tires",       "CHASSIS · TIRES & BRK",          "CHASIS · RUEDAS/FREN") \
  X(STR_ROTOR_BRK,           "rotor_brk",           "ROTOR / BRK",                    "DISCOS / FREN") \
  X(STR_CHASSIS_AIDS,        "chassis_aids",        "CHASSIS AIDS",                   "AYUDAS CHASIS") \
  X(STR_ARMED_OK,            "armed_ok",            "ARMED OK",                       "LISTAS OK") \
  X(STR_FIX_3D,              "fix_3d",              "FIX 3D",                         "FIJO 3D") \
  X(STR_SATS_WORD,           "sats_word",           "SATS",                           "SATS") \
  X(STR_25HZ_FIX,            "fix_25hz",            "25HZ FIX",                       "FIJO 25HZ") \
  X(STR_ENGINE_GEAR,         "engine_gear",         "ENGINE / GEAR",                  "MOTOR / MARCHA") \
  X(STR_EV_DRIVE,            "ev_drive",            "EV DRIVE",                       "TRAC. EV") \
  X(STR_BATT_PMU,            "batt_pmu",            "BATTERY / SY6970",               "BATERÍA / SY6970") \
  X(STR_NO_BATT,             "no_batt",             "NO BATT",                        "SIN BAT.") \
  X(STR_PAUSED,              "paused",              "PAUSED",                         "PAUSA") \
  X(STR_CHARGING,            "charging",            "CHARGING",                       "CARGANDO") \
  X(STR_USB_FULL,            "usb_full",            "USB FULL",                       "USB LLENA") \
  X(STR_CURRENT,             "current",             "CURRENT",                        "CORRIENTE") \
  X(STR_THERMAL,             "thermal",             "THERMAL",                        "TÉRMICA") \
  X(STR_TELEM_RATE,          "telem_rate",          "TELEMETRY RATE",                 "TASA TELEMETRÍA") \
  X(STR_MIC_FLASH_FLT,       "mic_flash_flt",       "INMP441 MIC · FLASH · PMU",      "MIC INMP441 · FLASH · PMU") \
  X(STR_RUN_SUMMARY,         "run_summary",         "RUN FINISHED SUMMARY",           "RESUMEN DE TANDA") \
  X(STR_BTN2_RESTART,        "btn2_restart",        "BTN2 / TAP: RESTART",            "BTN2 / TOCA: REINICIAR") \
  X(STR_USB_IGN_REMOVED,     "usb_ign_removed",     "USB / IGNITION POWER REMOVED",   "ALIMENTACIÓN USB DESCONECTADA") \
  X(STR_CANCEL_SLEEP_HINT,   "cancel_sleep_hint",   "ANY BUTTON OR TAP TO CANCEL",    "PULSA O TOCA PARA CANCELAR") \
  X(STR_SET_1,               "set_1",               "1. DATA SOURCE",                 "1. FUENTE DATOS") \
  X(STR_SET_2_EV,            "set_2_ev",            "2. EV PROFILE",                  "2. PERFIL EV") \
  X(STR_SET_2_RPM,           "set_2_rpm",           "2. REDLINE RPM",                 "2. LÍMITE RPM") \
  X(STR_SET_3,               "set_3",               "3. POWERTRAIN / EV",             "3. MOTOR / EV") \
  X(STR_SET_4,               "set_4",               "4. SIDE TOWERS LED",             "4. TORRES LED LAT.") \
  X(STR_SET_5,               "set_5",               "5. DELTA BAR MODE",              "5. BARRA DELTA LED") \
  X(STR_SET_6,               "set_6",               "9. OLED BRIGHTNESS",             "9. BRILLO OLED") \
  X(STR_SET_7,               "set_7",               "0. LED BRIGHTNESS",              "0. BRILLO LEDS") \
  X(STR_SET_8,               "set_8",               "6. UNITS",                       "6. UNIDADES") \
  X(STR_SET_9,               "set_9",               "7. AUDIO / MUTE",                "7. AUDIO / SILENCIO") \
  X(STR_SET_0,               "set_0",               "8. NIGHT STAGE",                 "8. MODO NOCHE") \
  X(STR_SET_A_VOL,           "set_a_vol",           "A. SPEAKER VOLUME",              "A. VOLUMEN ALTAVOZ") \
  X(STR_SET_B_BLE,           "set_b_ble",           "B. BLE HUB",                     "B. CONEXIONES BLE") \
  X(STR_SET_C_LANG,          "set_c_lang",          "C. LANGUAGE",                    "C. IDIOMA") \
  X(STR_SET_D_SLEEP,         "set_d_sleep",         "D. POWER OFF",                   "D. APAGAR HUD") \
  X(STR_CONFIRM_SLEEP,       "confirm_sleep",       "CONFIRM SLEEP?",                 "¿APAGAR HUD?") \
  X(STR_TAP_AGAIN_SLEEP,     "tap_again_sleep",     "TAP AGAIN NOW",                  "TOCA OTRA VEZ") \
  X(STR_SLEEP_SUB,           "sleep_sub",           "2x TAP / BTN3",                  "2x TOCAR / B3") \
  X(STR_LANG_VAL,            "lang_val",            "ENGLISH (EN)",                   "ESPAÑOL (ES)") \
  X(STR_VAL_ALL_ON,          "val_all_on",          "ALL ON",                         "TODO ACTIVO") \
  X(STR_VAL_MUTED,           "val_muted",           "MUTED",                          "SILENCIO") \
  X(STR_VAL_BEEP_ONLY,       "val_beep_only",       "BEEP ONLY",                      "SOLO PITIDOS") \
  X(STR_VAL_VOICE_ONLY,      "val_voice_only",      "VOICE ONLY",                     "SOLO VOZ") \
  X(STR_VAL_OBD_GPS,         "val_obd_gps",         "BLE OBD+GPS",                    "BLE OBD+GPS") \
  X(STR_VAL_GPS_ONLY,        "val_gps_only",        "GPS ONLY",                       "SOLO GPS") \
  X(STR_VAL_IMPERIAL,        "val_imperial",        "IMPERIAL (MPH)",                 "IMPERIAL (MPH)") \
  X(STR_VAL_METRIC,          "val_metric",          "METRIC (KM/H)",                  "MÉTRICO (KM/H)") \
  X(STR_VAL_NIGHT_ON,        "val_night_on",        "AMBER NIGHT ON",                 "NOCHE ÁMBAR ON") \
  X(STR_VAL_DAY_RGB,         "val_day_rgb",         "DAY RGB COLOR",                  "DÍA COLOR RGB") \
  X(STR_VAL_LEFT_RIGHT,      "val_left_right",      "LEFT -> RIGHT",                  "IZQ -> DER") \
  X(STR_VAL_SIDES_LR,        "val_sides_lr",        "SIDES (L/R)",                    "LADOS (I/D)") \
  X(STR_DBG_1,               "dbg_1",               "1. DEMO PHYSICS",                "1. FÍSICA DEMO") \
  X(STR_DBG_2,               "dbg_2",               "2. ZERO BMI088 IMU",             "2. CERO IMU BMI088") \
  X(STR_DBG_3,               "dbg_3",               "3. DEBUG OVERLAY",               "3. PANEL DEBUG") \
  X(STR_DBG_4,               "dbg_4",               "4. BLE HUB >>",                  "4. CONEXIONES BLE >>") \
  X(STR_DBG_5,               "dbg_5",               "5. DRAG TREE / STINT",           "5. ÁRBOL / TANDA") \
  X(STR_DBG_6,               "dbg_6",               "6. FAULT / DTC SIM",             "6. SIM. FALLOS / DTC") \
  X(STR_DBG_7,               "dbg_7",               "7. ABS/ESC/TC TEST",             "7. TEST ABS/ESC/TC") \
  X(STR_DBG_8,               "dbg_8",               "8. CLEAR DTCS / FLT",            "8. BORRAR DTCS / FLT") \
  X(STR_DBG_9,               "dbg_9",               "9. AUDIO + DANGER",              "9. AUDIO + PELIGRO") \
  X(STR_DBG_0,               "dbg_0",               "0. 150m BRK / SHIFT",            "0. 150m FRENO / LEDS") \
  X(STR_DBG_A,               "dbg_a",               "A. LED HW STROBE",               "A. TEST 23 LEDS") \
  X(STR_DBG_B,               "dbg_b",               "B. SY6970 / PMU",                "B. PMU / BATERÍA") \
  X(STR_DBG_C,               "dbg_c",               "C. TOUCH CALIBRATE",             "C. CALIBRAR TÁCTIL") \
  X(STR_DBG_D,               "dbg_d",               "D. RESET TOUCH CAL",             "D. RESTAURAR TÁCTIL") \
  X(STR_DBG_E,               "dbg_e",               "E. RAW GPS DEBUG >>",            "E. GPS RAW DEBUG >>") \
  X(STR_DBG_F,               "dbg_f",               "F. GNSS RATE MODE",              "F. MODO HZ GNSS") \
  X(STR_SENS_BTN,            "sens_btn",            "SENSORS (V4)",                   "SENSORES (V4)") \
  X(STR_DISMISS_BTN,         "dismiss_btn",         "DISMISS (TAP)",                  "CERRAR (TOCA)") \
  X(STR_AL_CRIT,             "al_crit",             "CRITICAL",                       "CRÍTICO") \
  X(STR_AL_WARN,             "al_warn",             "WARNING",                        "AVISO") \
  X(STR_AL_COLD,             "al_cold",             "COLD LIMIT",                     "FRÍO LÍM.") \
  X(STR_TCAL_1,              "tcal_1",              "TOUCH CALIBRATION (1/2)",        "CALIBRACIÓN TÁCTIL (1/2)") \
  X(STR_TCAL_2,              "tcal_2",              "TOUCH CALIBRATION (2/2)",        "CALIBRACIÓN TÁCTIL (2/2)") \
  X(STR_TCAL_LIFT,           "tcal_lift",           "LIFT FINGER, THEN HOLD THE (+) TARGET", "LEVANTA Y MANTÉN EL (+) OBJETIVO") \
  X(STR_TCAL_HOLD,           "tcal_hold",           "HOLD STEADY...",                 "MANTÉN FIRME...") \
  X(STR_TCAL_TL,             "tcal_tl",             "PRESS & HOLD TOP-LEFT (+)",      "PULSA ESQ. SUP. IZQ. (+)") \
  X(STR_TCAL_BR,             "tcal_br",             "PRESS & HOLD BOTTOM-RIGHT (+)",  "PULSA ESQ. INF. DER. (+)") \
  X(STR_TCAL_VER,            "tcal_ver",            "CALIBRATION VERIFY (DRAG / TAP)", "VERIFICAR TÁCTIL (ARRASTRA / TOCA)") \
  X(STR_HOLD_CANCEL_SLEEP,   "hold_cancel_sleep",   "CANCEL AUTO-SLEEP",              "CANCELAR AUTO-APAGADO") \
  X(STR_HOLD_DISMISS_RST,    "hold_dismiss_rst",    "DISMISS RESET WARN",             "CERRAR AVISO REINICIO") \
  X(STR_HOLD_PREV_ITEM,      "hold_prev_item",      "PREV MENU ITEM",                 "ELEMENTO ANTERIOR") \
  X(STR_HOLD_LOAD_STAGE,     "hold_load_stage",     "LOAD SELECTED STAGE",            "CARGAR TRAMO") \
  X(STR_HOLD_POWER_OFF,      "hold_power_off",      "POWER OFF HUD (SLEEP)",          "APAGAR HUD (REPOSO)") \
  X(STR_HOLD_CYCLE_VOL,      "hold_cycle_vol",      "CYCLE VOLUME PRESET",            "CAMBIAR VOLUMEN") \
  X(STR_HOLD_APPLY_SET,      "hold_apply_set",      "APPLY SETTING",                  "APLICAR AJUSTE") \
  X(STR_HOLD_RUN_DBG,        "hold_run_dbg",        "RUN DEBUG ACTION",               "EJECUTAR PRUEBA") \
  X(STR_HOLD_CLOSE_MENU,     "hold_close_menu",     "CLOSE MENU TO HUD",              "CERRAR MENÚ AL HUD") \
  X(STR_HOLD_RECCE_NA,       "hold_recce_na",       "RECCE: RALLY ONLY",              "RECCE SOLO RALLY") \
  X(STR_HOLD_OPEN_RECCE,     "hold_open_recce",     "OPEN RECCE MODE",                "ABRIR MODO RECCE") \
  X(STR_HOLD_STOP_RUN,       "hold_stop_run",       "STOP / RESET RUN",               "PARAR / REINICIAR") \
  X(STR_HOLD_ARM_PRO,        "hold_arm_pro",        "ARM PRO DRAG TREE",              "ARMAR ÁRBOL PRO") \
  X(STR_HOLD_ARM_SPT,        "hold_arm_spt",        "ARM SPT DRAG TREE",              "ARMAR ÁRBOL SPT") \
  X(STR_HOLD_ARM_F1,         "hold_arm_f1",         "ARM F1 5-LIGHTS START",          "ARMAR SALIDA F1") \
  X(STR_HOLD_ARM_WRC,        "hold_arm_wrc",        "ARM WRC 5s COUNTDOWN",           "ARMAR SALIDA WRC 5s") \
  X(STR_HOLD_DEEP_SLEEP,     "hold_deep_sleep",     "ENTER DEEP SLEEP",               "ENTRAR EN REPOSO") \
  X(STR_RECCE_PG_0,          "recce_pg_0",          "LINE",                           "TRAZADA") \
  X(STR_RECCE_PG_1,          "recce_pg_1",          "SURF",                           "FIRME") \
  X(STR_RECCE_PG_2,          "recce_pg_2",          "HAZARD",                         "PELIGRO") \
  X(STR_RECCE_PG_3,          "recce_pg_3",          "LINKS",                          "ENLACE") \
  X(STR_RECCE_MARK_NOTE,     "recce_mark_note",     "MARK NOTE",                      "MARCAR NOTA") \
  X(STR_RECCE_UNDO,          "recce_undo",          "UNDO",                           "DESHACER") \
  X(STR_RECCE_VERIFY_ON,     "recce_verify_on",     "VERIFY:ON",                      "VERIF:ON") \
  X(STR_RECCE_CAPTURE_ON,    "recce_capture_on",    "RECCE:ON",                       "RECCE:ON") \
  X(STR_RECCE_EXPORT,        "recce_export",        "EXPORT FLASH",                   "GUARDAR") \
  X(STR_RECCE_SAVE_DRIVE,    "recce_save_drive",    "SAVE & DRIVE >",                 "GUARDAR Y IR >") \
  X(STR_TIMESLIP_TITLE,      "timeslip_title",      "OFFICIAL DRAG TIMESLIP",         "ACTA OFICIAL DRAG") \
  X(STR_TRAP_SPEED,          "trap_speed",          "TRAP SPEED",                     "VEL. TRAMPA") \
  X(STR_TS_STAGE_BTN,        "ts_stage_btn",        "STAGE (BTN 2)",                  "ARMAR (BTN 2)") \
  X(STR_TS_EXIT_BTN,         "ts_exit_btn",         "EXIT (BTN 3)",                   "SALIR (BTN 3)") \
  X(STR_TS_MENU_BTN,         "ts_menu_btn",         "MENU (BTN 1)",                   "MENÚ (BTN 1)") \
  X(STR_DT_MODE_HDR,         "dt_mode_hdr",         "TREE LIGHT MODE",                "MODO DE ÁRBOL") \
  X(STR_DT_START_LIGHTS,     "dt_start_lights",     "START LIGHTS",                   "INICIAR LUCES") \
  X(STR_DT_TAP_B2,           "dt_tap_b2",           "TAP SCREEN / BTN 2",             "TOCA PANTALLA / B2") \
  X(STR_DT_GREEN_GO,         "dt_green_go",         "GREEN · GO!",                    "¡VERDE · YA!") \
  X(STR_DT_LAUNCH_NOW,       "dt_launch_now",       "LAUNCH NOW!",                    "¡SAL AHORA!") \
  X(STR_DT_WATCH_TREE,       "dt_watch_tree",       "WATCH TREE",                     "MIRA EL ÁRBOL") \
  X(STR_DT_EARLY_FOUL,       "dt_early_foul",       "TAP = EARLY FOUL",               "TOCAR = SALIDA NULA") \
  X(STR_DT_ABORT_TREE,       "dt_abort_tree",       "ABORT TREE",                     "ABORTAR ÁRBOL") \
  X(STR_DT_TAP_B3,           "dt_tap_b3",           "TAP OR BTN 3",                   "TOCA O BTN 3") \
  X(STR_BLE_TAB_1,           "ble_tab_1",           "1. OBD",                         "1. OBD") \
  X(STR_BLE_TAB_2,           "ble_tab_2",           "2. PHONE",                       "2. MÓVIL") \
  X(STR_BLE_TAB_3,           "ble_tab_3",           "3. CAM",                         "3. CÁMARA") \
  X(STR_PIT_TITLE,           "pit_title",           "TRACK-DAY & PIT HUB",            "BOXES Y PISTA") \
  X(STR_PIT_TAB_DRIVERS,     "pit_tab_drivers",     "1. DRIVERS",                     "1. PILOTOS") \
  X(STR_PIT_TAB_TRACKS,      "pit_tab_tracks",      "2. TRACKS",                      "2. CIRCUITOS") \
  X(STR_PIT_TAB_SYNC,        "pit_tab_sync",        "3. USB/DATA",                    "3. USB/DATOS") \
  X(STR_DRIVER_LBL,          "driver_lbl",          "DRIVER",                         "PILOTO") \
  X(STR_STINT_LBL,           "stint_lbl",           "STINT",                          "TANDA") \
  X(STR_NEW_STINT,           "new_stint",           "NEW STINT",                      "NUEVA TANDA") \
  X(STR_EDIT_TAG,            "edit_tag",            "EDIT PROFILE",                   "EDITAR PERFIL") \
  X(STR_DRV_BEST,            "drv_best",            "DRV BEST",                       "MEJOR PIL.") \
  X(STR_OVERALL_BEST,        "overall_best",        "OVERALL",                        "RÉCORD") \
  X(STR_BEATING_OVERALL,     "beating_overall",     "OVERALL!",                       "¡RÉCORD!") \
  X(STR_DRIVER_SWITCHED,     "driver_switched",     "DRIVER ACTIVE",                  "PILOTO ACTIVO") \
  X(STR_STINT_STARTED,       "stint_started",       "NEW STINT STARTED",              "NUEVA TANDA INICIADA") \
  X(STR_SET_SF_HERE,         "set_sf_here",         "SET S/F HERE",                   "FIJAR META AQUÍ") \
  X(STR_SYNC_SHEETS,         "sync_sheets",         "SYNC SHEETS",                    "SUBIR SHEETS") \
  X(STR_PIT_AP_START,        "pit_ap_start",        "PIT AP SETUP",                   "PORTAL WIFI") \
  X(STR_PIT_AP_STOP,         "pit_ap_stop",         "STOP PIT AP",                    "CERRAR PORTAL") \
  X(STR_LAP_VALID,           "lap_valid",           "VALID",                          "VÁLIDA") \
  X(STR_LAP_OUTLAP,          "lap_outlap",          "OUTLAP",                         "SALIDA") \
  X(STR_LAP_INLAP,           "lap_inlap",           "INLAP",                          "ENTRADA") \
  X(STR_LAP_INVALID,         "lap_invalid",         "INVALID",                        "INVÁLIDA") \
  X(STR_MARK_INLAP,          "mark_inlap",          "FLAG INLAP",                     "MARCAR ENTRADA") \
  X(STR_INLAP_ON,            "inlap_on",            "INLAP: ON",                      "V. BOX: ON") \
  X(STR_TOGGLE_AUTOSYNC,     "toggle_autosync",     "AUTO-SYNC WIFI",                 "AUTO-SUBIR WIFI") \
  X(STR_SYNC_IDLE,           "sync_idle",           "QUEUE READY",                    "COLA LISTA") \
  X(STR_SYNC_CONN,           "sync_conn",           "WIFI CONNECTING...",             "CONECTANDO WIFI...") \
  X(STR_SYNC_POST,           "sync_post",           "UPLOADING LAPS...",              "SUBIENDO VUELTAS...") \
  X(STR_SYNC_OK,             "sync_ok",             "SHEETS SYNCED!",                 "¡SHEETS SINCRONIZADO!") \
  X(STR_SYNC_ERR,            "sync_err",            "SYNC ERR (QUEUED)",              "ERROR RED (EN COLA)") \
  X(STR_SYNC_EMPTY,          "sync_empty",          "NO PENDING LAPS",                "SIN VUELTAS EN COLA") \
  X(STR_SYNC_NOCFG,          "sync_nocfg",          "SET WIFI/URL IN PIT AP",         "CONFIG WIFI/URL EN PORTAL") \
  X(STR_AP_ACTIVE,           "ap_active",           "AP: RALLY-HUD-SETUP",            "AP: RALLY-HUD-SETUP") \
  X(STR_TOAST_RUN_STOPPED,   "toast_run_stopped",   "RUN STOPPED",                    "TANDA DETENIDA") \
  X(STR_TOAST_CD_ABORT,      "toast_cd_abort",      "COUNTDOWN ABORTED",              "SALIDA ABORTADA") \
  X(STR_TOAST_PURPLE_SEC,    "toast_purple_sec",    "PURPLE SECTOR!",                 "¡SECTOR RÉCORD!") \
  X(STR_TOAST_COOL_LAP,      "toast_cool_lap",      "COOL-DOWN LAP · BRAKE COOL",     "VTA ENFRIAMIENTO · FRENOS") \
  X(STR_TOAST_HOT_LAP,       "toast_hot_lap",       "HOT LAP ARMED · FULL PUSH",      "VUELTA RÁPIDA · MÁX EMPUJE") \
  X(STR_TOAST_SF_CAPTURED,   "toast_sf_captured",   "S/F GATE SAVED (FLASH)",         "¡PUERTA META GUARDADA!") \
  X(STR_TOAST_TRACK_LOADED,  "toast_track_loaded",  "TRACK GATES LOADED",             "CIRCUITO CARGADO") \
  X(STR_TOAST_OBD_LINKED,    "toast_obd_linked",    "BLE OBD-II LINKED",              "BLE OBD-II CONECTADO") \
  X(STR_TOAST_DTC_CLEARED,   "toast_dtc_cleared",   "ECU DTCs CLEARED",               "FALLOS ECU BORRADOS") \
  X(STR_TOAST_PHN_LINKED,    "toast_phn_linked",    "PHONE BRIDGE LINKED!",           "¡PUENTE MÓVIL CONECTADO!") \
  X(STR_TOAST_CAM_LINKED,    "toast_cam_linked",    "CAMERA BLE LINKED!",             "¡CÁMARA BLE CONECTADA!") \
  X(STR_TOAST_CAM_REC_ON,    "toast_cam_rec_on",    "* CAM REC START",                "* CÁMARA GRABANDO") \
  X(STR_TOAST_CAM_REC_OFF,   "toast_cam_rec_off",   "CAM REC SAVED",                  "GRABACIÓN GUARDADA") \
  X(STR_TOAST_FLASH_ERR,     "toast_flash_err",     "INTERNAL FLASH ERR",             "ERROR MEMORIA INTERNA") \
  X(STR_PIT_LIMITER_ON,      "pit_limiter_on",      "PIT LIMITER ON (60)",            "LIMITADOR BOX ON (60)") \
  X(STR_PIT_LIMITER_OFF,     "pit_limiter_off",     "PIT LIMITER OFF",                "LIMITADOR BOX OFF") \
  X(STR_PIT_LIMIT_SHORT,     "pit_limit_short",     "PIT LIMITER",                    "LIMITADOR BOX") \
  X(STR_RESET_BESTS,         "reset_bests",         "RESET BESTS",                    "BORRAR RÉCORDS") \
  X(STR_PIT_AP_SHORT,        "pit_ap_short",        "PIT AP",                         "PORTAL AP") \
  X(STR_PROFILE_SAVED,       "profile_saved",       "PROFILE SAVED",                  "PERFIL GUARDADO") \
  X(STR_RECCE_TAB_LIVE,      "recce_tab_live",      "LIVE",                           "VIVO") \
  X(STR_RECCE_TAB_NOTES,     "recce_tab_notes",     "NOTES",                          "NOTAS") \
  X(STR_RECCE_TAB_TOOLS,     "recce_tab_tools",     "TOOLS",                          "HERRAM.") \
  X(STR_RECCE_DELETE,        "recce_delete",        "DELETE",                         "BORRAR") \
  X(STR_RECCE_EDIT,          "recce_edit",          "EDIT",                           "EDITAR") \
  X(STR_RECCE_SAVE_NOTE,     "recce_save_note",     "SAVE NOTE",                      "GUARDAR NOTA") \
  X(STR_RECCE_NO_NOTES,      "recce_no_notes",      "NO NOTES YET",                   "SIN NOTAS AÚN") \
  X(STR_RECCE_NOTE_DELETED,  "recce_note_deleted",  "NOTE DELETED",                   "NOTA BORRADA") \
  X(STR_RECCE_NOTE_UPDATED,  "recce_note_updated",  "NOTE UPDATED",                   "NOTA ACTUALIZADA") \
  X(STR_RECCE_NEW_PASS,      "recce_new_pass",      "NEW PASS",                       "NUEVA PASADA") \
  X(STR_RECCE_PLAY,          "recce_play",          "PLAY",                           "OÍR") \
  X(STR_LAP_DONE,            "lap_done",            "DONE",                           "FIN") \
  X(STR_TOAST_LAP_VALID,     "toast_lap_valid",     "LAP: VALID",                     "VUELTA: VÁLIDA") \
  X(STR_TOAST_BESTS_CLR,     "toast_bests_clr",     "SESSION BESTS CLEARED",          "RÉCORDS BORRADOS") \
  X(STR_TOAST_NO_GPS_FIX,    "toast_no_gps_fix",    "NO 3D GPS FIX",                  "SIN FIJO GPS 3D") \
  X(STR_TOAST_AUTO_SYNC_ON,  "toast_auto_sync_on",  "AUTO-SYNC: ON",                  "SINC. AUTO: SÍ") \
  X(STR_TOAST_AUTO_SYNC_OFF, "toast_auto_sync_off", "AUTO-SYNC: OFF",                 "SINC. AUTO: NO") \
  X(STR_TOAST_NIGHT_ON,      "toast_night_on",      "NIGHT STAGE AMBER",              "MODO NOCHE ÁMBAR") \
  X(STR_TOAST_DAY_RGB,       "toast_day_rgb",       "DAY RGB MODE",                   "MODO DÍA RGB") \
  X(STR_TOAST_IMU_ZEROED,    "toast_imu_zeroed",    "IMU & PEAKS ZEROED",             "IMU Y PICOS A CERO") \
  X(STR_TOAST_DASH_NO_CD,    "toast_dash_no_cd",    "DASH MODE · NO COUNTDOWN",       "MODO CUADRO · SIN SALIDA") \
  X(STR_HOLD_DASH_NO_CD,     "hold_dash_no_cd",     "DASH MODE · LIVE GAUGES",        "MODO CUADRO · EN VIVO") \
  X(STR_HOLD_EXIT_OVERLAY,   "hold_exit_overlay",   "CLOSE OVERLAY",                  "CERRAR PANEL") \
  X(STR_HOLD_EXIT_RECCE,     "hold_exit_recce",     "EXIT RECCE MODE",                "SALIR DE RECCE") \
  X(STR_HOLD_RECCE_TAB,      "hold_recce_tab",      "NEXT RECCE TAB",                 "SIG. PESTAÑA RECCE") \
  X(STR_HOLD_RECCE_UNDO,     "hold_recce_undo",     "UNDO / DELETE NOTE",             "DESHACER / BORRAR") \
  X(STR_HOLD_BLE_SCAN,       "hold_ble_scan",       "SCAN BLE DEVICES",               "BUSCAR DISP. BLE") \
  X(STR_HOLD_EXIT_TIMESLIP,  "hold_exit_timeslip",  "EXIT DRAG TIMESLIP",             "SALIR DE ACTA DRAG") \
  X(STR_RESTART,             "restart",             "RESTART",                        "REINICIAR") \
  X(STR_PIT_FLT_ALL,         "pit_flt_all",         "ALL",                            "TODOS") \
  X(STR_PIT_FLT_SPAIN,       "pit_flt_spain",       "SPAIN",                          "ESPAÑA") \
  X(STR_FREE_RALLY_FLAGS,    "free_rally_flags",    "FREE RALLY (SET FLAGS)",         "RALLY LIBRE (BALIZAS)") \
  X(STR_FREE_RALLY,          "free_rally",          "FREE RALLY",                     "RALLY LIBRE") \
  X(STR_FREE_SF_LOOP,        "free_sf_loop",        "FREE S/F LOOP",                  "BUCLE S/M LIBRE") \
  X(STR_TO_FINISH_FLAG,      "to_finish_flag",      "TO FINISH FLAG",                 "A BALIZA META") \
  X(STR_AT_STARTLINE_READY,  "at_startline_ready",  "AT STARTLINE · READY",           "EN SALIDA · LISTO") \
  X(STR_GO_TO_START,         "go_to_start",         "GO TO START",                    "IR A SALIDA")

enum StrId : uint16_t {
#define HUD_I18N_ENUM(id, key, en, es) id,
    HUD_I18N_LIST(HUD_I18N_ENUM)
#undef HUD_I18N_ENUM
    STR_COUNT
};

static constexpr const char* const kHudStrEn[STR_COUNT] = {
#define HUD_I18N_EN(id, key, en, es) en,
    HUD_I18N_LIST(HUD_I18N_EN)
#undef HUD_I18N_EN
};

static constexpr const char* const kHudStrEs[STR_COUNT] = {
#define HUD_I18N_ES(id, key, en, es) es,
    HUD_I18N_LIST(HUD_I18N_ES)
#undef HUD_I18N_ES
};

static constexpr const char* const kHudStrKeys[STR_COUNT] = {
#define HUD_I18N_KEY(id, key, en, es) key,
    HUD_I18N_LIST(HUD_I18N_KEY)
#undef HUD_I18N_KEY
};

static_assert((sizeof(kHudStrEn) / sizeof(kHudStrEn[0])) == STR_COUNT, "kHudStrEn length mismatch");
static_assert((sizeof(kHudStrEs) / sizeof(kHudStrEs[0])) == STR_COUNT, "kHudStrEs length mismatch");
static_assert((sizeof(kHudStrKeys) / sizeof(kHudStrKeys[0])) == STR_COUNT, "kHudStrKeys length mismatch");

class HudI18n {
public:
    static HudI18n& instance() {
        static HudI18n inst;
        return inst;
    }

    void begin(UiLang initialLang) {
        UiLang safeL = (initialLang < LANG_COUNT) ? initialLang : LANG_EN;
        curLang_.store(safeL, std::memory_order_release);
        requestedLang_.store(safeL, std::memory_order_release);
        reloadRequested_.store(false, std::memory_order_release);
#ifdef ARDUINO
        loadFromLittleFs(safeL);
#endif
    }

    UiLang lang() const {
        return (UiLang)curLang_.load(std::memory_order_acquire);
    }

    // Non-blocking UI thread call: switches compiled-in fallback immediately and queues
    // deferred single-pass LittleFS override reload on Core 0 under xSdMutex.
    void requestLangReload(UiLang l) {
        UiLang safeL = (l < LANG_COUNT) ? l : LANG_EN;
        curLang_.store(safeL, std::memory_order_release);
        requestedLang_.store(safeL, std::memory_order_release);
        reloadRequested_.store(true, std::memory_order_release);
    }

    // Immediate switch for single-threaded setup() or native unit tests.
    void setLang(UiLang l) {
        UiLang safeL = (l < LANG_COUNT) ? l : LANG_EN;
        curLang_.store(safeL, std::memory_order_release);
        requestedLang_.store(safeL, std::memory_order_release);
        reloadRequested_.store(false, std::memory_order_release);
#ifdef ARDUINO
        loadFromLittleFs(safeL);
#endif
    }

    const char* get(StrId id, UiLang l) const {
        if (id >= STR_COUNT) return "";
        UiLang safeL = (l < LANG_COUNT) ? l : LANG_EN;
        uint8_t idx = activeSlot_.load(std::memory_order_acquire) & 1U;
        const Slot& sl = slots_[idx];
        if (sl.valid && sl.lang == safeL) {
            const char* ov = sl.ptrs[id];
            if (ov != nullptr && ov[0] != '\0') {
                return ov;
            }
        }
        return (safeL == LANG_ES) ? kHudStrEs[id] : kHudStrEn[id];
    }

    // Single-pass O(N) JSON parser into the inactive double-buffer slot, followed by
    // an atomic slot swap so concurrent readers on Core 0/Core 1 never observe UAF or torn data.
    bool loadFromJsonBuffer(const char* jsonBuf, size_t len, UiLang targetLang) {
        if (!jsonBuf || len < 2) return false;
        UiLang safeL = (targetLang < LANG_COUNT) ? targetLang : LANG_EN;
        ensureKeyIndex();

        uint8_t nextIdx = (uint8_t)((activeSlot_.load(std::memory_order_acquire) ^ 1U) & 1U);
        Slot& sl = slots_[nextIdx];
        if (!sl.pool) {
            sl.pool = allocPool();
            if (!sl.pool) return false;
        }
        for (uint16_t i = 0; i < STR_COUNT; i++) sl.ptrs[i] = nullptr;
        sl.used = 0;
        sl.lang = safeL;
        sl.valid = false;

        size_t pos = 0;
        hud_pure::json_detail::skipWs(jsonBuf, len, pos);
        if (pos >= len || jsonBuf[pos] != '{') return false;
        pos++;

        char valBuf[128];
        uint16_t loadedCount = 0;
        while (pos < len) {
            hud_pure::json_detail::skipWs(jsonBuf, len, pos);
            if (pos >= len || jsonBuf[pos] == '}') break;
            if (jsonBuf[pos] == ',') { pos++; continue; }
            if (jsonBuf[pos] != '"') {
                size_t nextPos = hud_pure::json_detail::skipValue(jsonBuf, len, pos);
                pos = (nextPos > pos) ? nextPos : (pos + 1);
                continue;
            }
            size_t ks = pos + 1;
            size_t ke = hud_pure::json_detail::skipString(jsonBuf, len, pos);
            size_t keyLen = (ke > ks) ? (ke - 1 - ks) : 0;
            pos = ke;
            hud_pure::json_detail::skipWs(jsonBuf, len, pos);
            if (pos >= len || jsonBuf[pos] != ':') continue;
            pos++;
            hud_pure::json_detail::skipWs(jsonBuf, len, pos);
            if (pos >= len) break;

            if (jsonBuf[pos] == '"') {
                size_t p = pos + 1;
                size_t oi = 0;
                while (p < len) {
                    char c = jsonBuf[p++];
                    if (c == '\\' && p < len) {
                        char esc = jsonBuf[p++];
                        char decoded = esc;
                        if (esc == 'n') decoded = '\n';
                        else if (esc == 'r') decoded = '\r';
                        else if (esc == 't') decoded = '\t';
                        if (oi + 1 < sizeof(valBuf)) valBuf[oi++] = decoded;
                        continue;
                    }
                    if (c == '"') break;
                    if (oi + 1 < sizeof(valBuf)) valBuf[oi++] = c;
                }
                valBuf[oi] = '\0';
                pos = p;

                if (oi > 0 && keyLen > 0) {
                    uint16_t strId = lookupKeyId(jsonBuf + ks, keyLen);
                    if (strId < STR_COUNT) {
                        size_t need = oi + 1;
                        if (sl.used + need <= POOL_CAP) {
                            char* dst = sl.pool + sl.used;
                            memcpy(dst, valBuf, need);
                            sl.used += need;
                            sl.ptrs[strId] = dst;
                            loadedCount++;
                        }
                    }
                }
            } else {
                pos = hud_pure::json_detail::skipValue(jsonBuf, len, pos);
            }
        }

        sl.valid = (loadedCount > 0);
        activeSlot_.store(nextIdx, std::memory_order_release);
        return sl.valid;
    }

    void clearOverrides() {
        uint8_t nextIdx = (uint8_t)((activeSlot_.load(std::memory_order_acquire) ^ 1U) & 1U);
        Slot& sl = slots_[nextIdx];
        for (uint16_t i = 0; i < STR_COUNT; i++) sl.ptrs[i] = nullptr;
        sl.used = 0;
        sl.valid = false;
        activeSlot_.store(nextIdx, std::memory_order_release);
    }

#ifdef ARDUINO
    // Called on Core 0 outside xDataMutex. Takes sdMutex before accessing LittleFS.
    void processPendingReload(SemaphoreHandle_t sdMutex) {
        if (!reloadRequested_.exchange(false, std::memory_order_acq_rel)) return;
        UiLang target = (UiLang)requestedLang_.load(std::memory_order_acquire);
        if (sdMutex) {
            if (xSemaphoreTake(sdMutex, pdMS_TO_TICKS(150)) != pdTRUE) {
                reloadRequested_.store(true, std::memory_order_release);
                return;
            }
            loadFromLittleFs(target);
            xSemaphoreGive(sdMutex);
        } else {
            loadFromLittleFs(target);
        }
    }

    // Must be called only while caller holds xSdMutex (or during single-threaded setup()).
    bool loadFromLittleFs(UiLang l) {
        const char* path = (l == LANG_ES) ? "/lang/es.json" : "/lang/en.json";
        if (!LittleFS.exists(path)) {
            clearOverrides();
            return false;
        }
        File f = LittleFS.open(path, "r");
        if (!f || f.size() <= 2 || f.size() > 32768) {
            if (f) f.close();
            clearOverrides();
            return false;
        }
        size_t sz = (size_t)f.size();
        char* jsonBuf = (char*)ps_malloc(sz + 1);
        if (!jsonBuf) jsonBuf = (char*)malloc(sz + 1);
        if (!jsonBuf) {
            f.close();
            return false;
        }
        size_t rd = f.readBytes(jsonBuf, sz);
        f.close();
        jsonBuf[rd] = '\0';

        bool ok = loadFromJsonBuffer(jsonBuf, rd, l);
        free(jsonBuf);
        return ok;
    }
#endif

private:
    HudI18n() = default;
    static constexpr size_t POOL_CAP = 12288;
    static constexpr uint16_t HASH_CAP = 1024; // Power of 2, > 2x STR_COUNT
    static constexpr uint16_t HASH_EMPTY = 0xFFFFU;

    struct Slot {
        char* pool = nullptr;
        size_t used = 0;
        const char* ptrs[STR_COUNT] = { nullptr };
        UiLang lang = LANG_EN;
        bool valid = false;
    };

    Slot slots_[2];
    std::atomic<uint8_t> activeSlot_{0};
    std::atomic<uint8_t> curLang_{LANG_EN};
    std::atomic<uint8_t> requestedLang_{LANG_EN};
    std::atomic<bool> reloadRequested_{false};

    uint16_t keyHash_[HASH_CAP] = {};
    bool keyHashReady_ = false;

    static char* allocPool() {
#ifdef ARDUINO
        char* p = (char*)ps_malloc(POOL_CAP);
        if (p) return p;
#endif
        return (char*)malloc(POOL_CAP);
    }

    static uint32_t fnv1aKey(const char* s, size_t n) {
        uint32_t h = 2166136261UL;
        for (size_t i = 0; i < n; i++) {
            h ^= (uint8_t)s[i];
            h *= 16777619UL;
        }
        return h;
    }

    void ensureKeyIndex() {
        if (keyHashReady_) return;
        for (uint16_t i = 0; i < HASH_CAP; i++) keyHash_[i] = HASH_EMPTY;
        for (uint16_t id = 0; id < STR_COUNT; id++) {
            size_t klen = strlen(kHudStrKeys[id]);
            uint16_t slot = (uint16_t)(fnv1aKey(kHudStrKeys[id], klen) & (HASH_CAP - 1U));
            while (keyHash_[slot] != HASH_EMPTY) {
                slot = (uint16_t)((slot + 1U) & (HASH_CAP - 1U));
            }
            keyHash_[slot] = id;
        }
        keyHashReady_ = true;
    }

    uint16_t lookupKeyId(const char* key, size_t keyLen) const {
        uint16_t slot = (uint16_t)(fnv1aKey(key, keyLen) & (HASH_CAP - 1U));
        for (uint16_t probe = 0; probe < HASH_CAP; probe++) {
            uint16_t id = keyHash_[slot];
            if (id == HASH_EMPTY) return STR_COUNT;
            if (strlen(kHudStrKeys[id]) == keyLen && memcmp(kHudStrKeys[id], key, keyLen) == 0) {
                return id;
            }
            slot = (uint16_t)((slot + 1U) & (HASH_CAP - 1U));
        }
        return STR_COUNT;
    }
};

inline const char* hudTr(StrId id, UiLang lang) {
    return HudI18n::instance().get(id, lang);
}

inline const char* hudTr(StrId id) {
    return HudI18n::instance().get(id, HudI18n::instance().lang());
}

// Visual display labels for the 4x8 Recce modifier grid.
// IMPORTANT: Internal RecceNote::mods storage continues to use English canonical tokens
// so codriver_soundbank.h WAV playback remains 100% untouched.
inline const char* hudRecceModLabel(uint8_t page, uint8_t chipIdx, UiLang lang) {
    static const char* const kEn[4][8] = {
        {"TIGHTENS", "OPENS", "LONG", "SHORT", "DON'T CUT", "CUT", "SQUARE", "HALF LONG"},
        {"GOOD CAMB", "BAD CAMB", "SURF CHG", "GRAVEL", "TARMAC", "DIRTY", "WATER", "SLIPPERY"},
        {"CREST", "JUMP", "BUMP", "DIP", "NARROWS", "WIDE", "CAUTION", "DANGER"},
        {"INTO", "AND", "THEN", "ONTO", "KEEP IN", "KEEP OUT", "OVER CREST", "FINISH"}
    };
    static const char* const kEs[4][8] = {
        {"SE CIERRA", "ABRE", "LARGA", "CORTA", "NO CORTAR", "CORTAR", "ESCUADRA", "MED. LARGA"},
        {"PERALTE +", "CONTRAPER.", "CAMB. FIRME", "TIERRA", "ASFALTO", "SUCIO", "AGUA", "RESBALA"},
        {"RASANTE", "SALTO", "BACHE", "BADÉN", "ESTRECHA", "ANCHA", "OJO / ATENC.", "¡PELIGRO!"},
        {"PARA", "Y", "LUEGO", "EN", "MANT. DENT.", "MANT. FUERA", "POR RASANTE", "META"}
    };
    uint8_t p = page & 0x03U;
    uint8_t c = chipIdx & 0x07U;
    return (lang == LANG_ES) ? kEs[p][c] : kEn[p][c];
}
