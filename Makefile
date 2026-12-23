.PHONY: test mac-app firmware demo clean

CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Werror -std=c11 -Iinclude -Imac-ble-mic

test:
	$(CC) $(CFLAGS) mac-ble-mic/AudioRing.c tests/test_audio_ring.c -lm -o /tmp/test_audio_ring
	/tmp/test_audio_ring
	rm -f /tmp/test_audio_ring

mac-app:
	chmod +x mac-ble-mic/build.sh
	./mac-ble-mic/build.sh

firmware:
	pio run -e touch-ble-keyboard-ble-mic

demo:
	open demo/index.html

clean:
	rm -rf mac-ble-mic/.build /tmp/test_audio_ring
