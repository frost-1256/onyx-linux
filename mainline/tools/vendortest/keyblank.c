/*
 * Power button -> blank the panel, wait 2 s, unblank it and show the second
 * picture, as the vendor's own suspend/resume does. keyblank <pic-after.bgra>
 */
#include <fcntl.h>
#include <linux/input.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main(int argc, char **argv)
{
	struct pollfd p[16];
	struct input_event e;
	char s[128];
	int n = 0, count = 0;

	for (int i = 0; i < 16; i++) {
		snprintf(s, sizeof(s), "/dev/input/event%d", i);
		if ((p[n].fd = open(s, O_RDONLY | O_NONBLOCK)) >= 0)
			p[n++].events = POLLIN;
	}
	if (argc < 2 || !n)
		return 1;
	setvbuf(stdout, 0, _IOLBF, 0);
	while (poll(p, n, -1) > 0) {
		int hit = 0;

		for (int i = 0; i < n; i++)
			while (read(p[i].fd, &e, sizeof(e)) == sizeof(e))
				hit |= e.type == EV_KEY && e.code == KEY_POWER && e.value == 1;
		if (!hit)
			continue;
		snprintf(s, sizeof(s), "fbshow blank; sleep 2; fbshow show %s; fbshow unblank; fbshow show %s", argv[1], argv[1]);
		printf("cycle %d: %d\n", ++count, system(s));
		for (int i = 0; i < n; i++)
			while (read(p[i].fd, &e, sizeof(e)) == sizeof(e))
				;
	}
	return 0;
}
