#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <linux/input.h>
#include <signal.h>
#include <sys/time.h>
#include <glob.h>

#include <msettings.h>

#define VOLUME_MIN 		0
#define VOLUME_MAX 		20
#define BRIGHTNESS_MIN 	0
#define BRIGHTNESS_MAX 	10

// rgb30: must match platform/platform.h
#define CODE_SELECT		314
#define CODE_START		315
#define CODE_PLUS		115
#define CODE_MINUS		114

#define RELEASED	0
#define PRESSED		1
#define REPEAT		2

#define INPUT_COUNT 8

static int inputs[INPUT_COUNT] = {};
static volatile int quit = 0;

static void on_term(int sig) {
	(void)sig;
	quit = 1;
}

static uint32_t now_ms(void) {
	struct timeval tod;
	gettimeofday(&tod, NULL);
	return tod.tv_sec * 1000 + tod.tv_usec / 1000;
}

// The rk-headset jack reports through extcon (dArkOS's udev rule switches the
// Playback Path on its change events). If there is no extcon cable entry,
// follow the path dArkOS last set. Returns 1 for headphones, 0 for speaker.
static int headphones_in(void) {
	static char state_path[128] = "";
	static int searched = 0;
	char buf[32] = "";

	if (!searched) {
		searched = 1;
		glob_t g;
		if (glob("/sys/class/extcon/*/cable.*/name", 0, NULL, &g) == 0) {
			for (size_t i = 0; i < g.gl_pathc; i++) {
				FILE *f = fopen(g.gl_pathv[i], "r");
				if (!f) continue;
				int match = fgets(buf, sizeof(buf), f) && strncmp(buf, "Headphone", 9) == 0;
				fclose(f);
				if (match) {
					snprintf(state_path, sizeof(state_path), "%s", g.gl_pathv[i]);
					strcpy(strrchr(state_path, '/'), "/state");
					break;
				}
			}
			globfree(&g);
		}
		printf("keymon: jack from %s\n", state_path[0] ? state_path : "Playback Path"); fflush(stdout);
	}

	if (state_path[0]) {
		FILE *f = fopen(state_path, "r");
		if (!f) return 0;
		int in = fgets(buf, sizeof(buf), f) && buf[0] == '1';
		fclose(f);
		return in;
	}

	int in = 0;
	FILE *p = popen("amixer sget 'Playback Path' 2>/dev/null", "r");
	if (!p) return 0;
	char line[128];
	while (fgets(line, sizeof(line), p))
		if (strstr(line, "Item0:") && strstr(line, "'HP")) in = 1;
	pclose(p);
	return in;
}

// Start held turns the volume keys into brightness keys (BTN_MOD_BRIGHTNESS
// in platform.h). Not while Select is also held: Select+Start is Menu.
static void adjust_up(int brightness_mod) {
	uint32_t val;

	if (brightness_mod) {
		val = GetBrightness();
		if (val < BRIGHTNESS_MAX) SetBrightness(++val);
	}
	else {
		val = GetVolume();
		if (val < VOLUME_MAX) SetVolume(++val);
	}
}

static void adjust_down(int brightness_mod) {
	uint32_t val;

	if (brightness_mod) {
		val = GetBrightness();
		if (val > BRIGHTNESS_MIN) SetBrightness(--val);
	}
	else {
		val = GetVolume();
		if (val > VOLUME_MIN) SetVolume(--val);
	}
}

int main(int argc, char *argv[]) {
	(void)argc;
	(void)argv;

	struct sigaction sa = {0};
	sa.sa_handler = on_term;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);

	InitSettings();

	char path[32];
	for (int i = 0; i < INPUT_COUNT; i++) {
		snprintf(path, sizeof(path), "/dev/input/event%i", i);
		inputs[i] = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	}

	struct input_event ev;
	uint32_t then = now_ms();
	uint32_t up_repeat_at = 0;
	uint32_t down_repeat_at = 0;
	int select_pressed = 0;
	int start_pressed = 0;
	int up_pressed = 0;
	int up_just_pressed = 0;
	int down_pressed = 0;
	int down_just_pressed = 0;
	uint32_t jack_check_at = 0;

	while (!quit) {
		uint32_t now = now_ms();
		int ignore = (now - then) > 1000;

		for (int i = 0; i < INPUT_COUNT; i++) {
			if (inputs[i] < 0) continue;

			while (read(inputs[i], &ev, sizeof(ev)) == sizeof(ev)) {
				if (ignore) continue;
				if (ev.type != EV_KEY || ev.value > REPEAT) continue;

				switch (ev.code) {
					case CODE_SELECT:
						select_pressed = ev.value;
					break;
					case CODE_START:
						start_pressed = ev.value;
					break;
					case CODE_PLUS:
						up_pressed = up_just_pressed = ev.value;
						if (ev.value) up_repeat_at = now + 300;
					break;
					case CODE_MINUS:
						down_pressed = down_just_pressed = ev.value;
						if (ev.value) down_repeat_at = now + 300;
					break;
					default:
					break;
				}
			}
		}

		if (ignore) {
			select_pressed = 0;
			start_pressed = 0;
			up_pressed = up_just_pressed = 0;
			down_pressed = down_just_pressed = 0;
			up_repeat_at = 0;
			down_repeat_at = 0;
		}

		if (up_just_pressed || (up_pressed && now >= up_repeat_at)) {
			adjust_up(start_pressed && !select_pressed);
			if (up_just_pressed) up_just_pressed = 0;
			else up_repeat_at += 100;
		}

		if (down_just_pressed || (down_pressed && now >= down_repeat_at)) {
			adjust_down(start_pressed && !select_pressed);
			if (down_just_pressed) down_just_pressed = 0;
			else down_repeat_at += 100;
		}

		if (now >= jack_check_at) {
			int jack = headphones_in();
			if (jack != GetJack()) SetJack(jack);
			jack_check_at = now + 1000;
		}

		then = now;
		usleep(16666);
	}

	for (int i = 0; i < INPUT_COUNT; i++)
		if (inputs[i] >= 0) close(inputs[i]);

	QuitSettings();
	return 0;
}
