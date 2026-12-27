// rgb30

#ifndef PLATFORM_H
#define PLATFORM_H

///////////////////////////////

#ifdef SDL
#	include "sdl.h"
#endif

///////////////////////////////

// Powkiddy RGB30 (Rockchip RK3566) running on top of dArkOS. Built-in controls
// are read as raw evdev events; codes come from the dArkOS rk3566-rgb30.dtb.

///////////////////////////////

#define BUTTON_UP		BUTTON_NA
#define BUTTON_DOWN		BUTTON_NA
#define BUTTON_LEFT		BUTTON_NA
#define BUTTON_RIGHT	BUTTON_NA

#define BUTTON_SELECT	BUTTON_NA
#define BUTTON_START	BUTTON_NA

#define BUTTON_A		BUTTON_NA
#define BUTTON_B		BUTTON_NA
#define BUTTON_X		BUTTON_NA
#define BUTTON_Y		BUTTON_NA

#define BUTTON_L1		BUTTON_NA
#define BUTTON_R1		BUTTON_NA
#define BUTTON_L2		BUTTON_NA
#define BUTTON_R2		BUTTON_NA
#define BUTTON_L3		BUTTON_NA
#define BUTTON_R3		BUTTON_NA
#define BUTTON_L4		BUTTON_NA
#define BUTTON_R4		BUTTON_NA

#define BUTTON_MENU		BUTTON_NA
#define BUTTON_MENU_ALT	BUTTON_NA
#define	BUTTON_POWER	116
#define	BUTTON_PLUS		BUTTON_NA
#define	BUTTON_MINUS	BUTTON_NA

///////////////////////////////
// retrogame_joypad (singleadc-joypad)

#define CODE_UP			544	// BTN_DPAD_UP
#define CODE_DOWN		545	// BTN_DPAD_DOWN
#define CODE_LEFT		546	// BTN_DPAD_LEFT
#define CODE_RIGHT		547	// BTN_DPAD_RIGHT

#define CODE_SELECT		314
#define CODE_START		315

// The physical A button sends BTN_EAST (305) and B sends BTN_SOUTH (304),
// the reverse of the device tree's labels (measured on hardware).
#define CODE_A			305
#define CODE_B			304
#define CODE_X			307
#define CODE_Y			308

#define CODE_L1			310
#define CODE_R1			311
#define CODE_L2			312
#define CODE_R2			313
#define CODE_L4			CODE_NA
#define CODE_R4			CODE_NA
#define CODE_L3			317
#define CODE_R3			318

// BTN_MODE is in the shared RK3566 device tree as "BTN_F", but the RGB30
// doesn't wire it (no button sent it on hardware), so Select+Start acts as
// Menu (see platform.c). Kept in case a revision has the button.
#define CODE_MENU		316
#define CODE_MENU_ALT	CODE_NA
// Tells minput, which quits on Select+Start, to quit on Menu instead.
#define MENU_IS_SELECT_START 1
#define CODE_POWER		116	// rk805 pwrkey

#define CODE_PLUS		115	// gpio-keys
#define CODE_MINUS		114

///////////////////////////////
// External (Bluetooth/USB) pads only; the built-in pad is read via evdev.

#define JOY_UP			JOY_NA
#define JOY_DOWN		JOY_NA
#define JOY_LEFT		JOY_NA
#define JOY_RIGHT		JOY_NA

#define JOY_SELECT		6
#define JOY_START		7

#define JOY_A			0
#define JOY_B			1
#define JOY_X			3
#define JOY_Y			2

#define JOY_L1			4
#define JOY_R1			5
#define JOY_L2			10
#define JOY_R2			11
#define JOY_L4			JOY_NA
#define JOY_R4			JOY_NA
#define JOY_L3			9
#define JOY_R3			12

#define JOY_MENU		8
#define JOY_POWER		JOY_NA
#define JOY_PLUS		JOY_NA
#define JOY_MINUS		JOY_NA

///////////////////////////////
// USER-ASSIGNABLE BUTTONS

#define BTN_FN1			BTN_NONE
#define BTN_FN2			BTN_NONE
#define BTN_FN3			BTN_NONE
#define BTN_FN1_NAME	""
#define BTN_FN2_NAME	""
#define BTN_FN3_NAME	""

///////////////////////////////

#define AXIS_L2			AXIS_NA
#define AXIS_R2			AXIS_NA

#define AXIS_LX			0
#define AXIS_LY			1
#define AXIS_RX			3
#define AXIS_RY			4

///////////////////////////////

#define BTN_RESUME			BTN_X
#define BTN_SLEEP 			BTN_POWER
#define BTN_WAKE 			BTN_POWER
#define BTN_MOD_VOLUME 		BTN_NONE
// No Menu button: Start + volume is brightness (keymon does the same). The
// panel has no colour temperature control.
#define BTN_MOD_BRIGHTNESS 	BTN_START
#define BTN_MOD_COLORTEMP 	BTN_NONE
#define BTN_MOD_PLUS 		BTN_PLUS
#define BTN_MOD_MINUS 		BTN_MINUS

///////////////////////////////

#define FIXED_SCALE 	2
#define FIXED_WIDTH		720
#define FIXED_HEIGHT	720
#define FIXED_BPP		2
#define FIXED_DEPTH		(FIXED_BPP * 8)
#define FIXED_PITCH		(FIXED_WIDTH * FIXED_BPP)
#define FIXED_SIZE		(FIXED_PITCH * FIXED_HEIGHT)

///////////////////////////////

// Same 720x720 layout as the RG CubeXX (workspace/h700/platform/platform.h).
#define MAIN_ROW_COUNT 10
#define QUICK_SWITCHER_COUNT 3
#define PADDING 5

///////////////////////////////

// launch.sh bind-mounts /roms/NextUI (dArkOS EASYROMS partition) here.
#define SDCARD_PATH "/mnt/SDCARD"
#define MUTE_VOLUME_RAW 0

// From the DSI panel timings in dArkOS's rk3566-rgb30.dtb:
// 36.5 MHz / (814 x 749).
#define SCREEN_FPS 59.867

// Close the audio device before suspend: an ALSA PCM left open across
// suspend-to-RAM takes SDL about 10s to close on wake, freezing the UI.
#define SND_CLOSE_ON_SLEEP 1
#define MAX_LIGHTS 0

///////////////////////////////

#endif
