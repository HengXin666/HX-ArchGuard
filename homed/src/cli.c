// hx-archguard: command line client for org.hx.ArchGuard1.Home
#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <systemd/sd-bus.h>
#include <time.h>

#define BUS_NAME "org.hx.ArchGuard1"
#define BUS_PATH "/org/hx/ArchGuard1"
#define BUS_IFACE "org.hx.ArchGuard1.Home"

static void usage(void)
{
	fputs("usage: hx-archguard [--bus-address ADDR] COMMAND\n"
		  "  mode [off|audit|enforce]   show or set the mode (setting needs authorization)\n"
		  "  target                     show the guarded directory\n"
		  "  rules                      list rules\n"
		  "  allow EXE PATTERN          add an allow rule (EXE may be *)\n"
		  "  deny EXE PATTERN           add a deny rule\n"
		  "  rm ID                      remove a rule\n"
		  "  events [-n N] [-f]         recent events, oldest first; -f keeps following\n"
		  "PATTERN: * | prefix* (at most 32 bytes) | exact name\n",
		  stderr);
}

static int fail(const char *what, sd_bus_error *e, int r)
{
	fprintf(stderr, "%s: %s\n", what, e && e->message ? e->message : strerror(-r));
	sd_bus_error_free(e);
	return 1;
}

static void print_event(uint64_t id, const char *op, const char *name, uint32_t pid, uint32_t uid,
						const char *exe, const char *comm, const char *verdict, uint64_t usec)
{
	time_t t = usec / 1000000;
	struct tm tm;
	char ts[32];
	localtime_r(&t, &tm);
	strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &tm);
	printf("%s #%llu %-10s %-7s %-24s exe=%s comm=%s pid=%u uid=%u\n", ts, (unsigned long long)id,
		   verdict, op, name, exe, comm, pid, uid);
}

static int read_event(sd_bus_message *m, int in_struct)
{
	uint64_t id, usec;
	const char *op, *name, *exe, *comm, *verdict;
	uint32_t pid, uid;
	int r = sd_bus_message_read(m, in_struct ? "(tssuussst)" : "tssuussst", &id, &op, &name, &pid,
								&uid, &exe, &comm, &verdict, &usec);
	if (r > 0) {
		print_event(id, op, name, pid, uid, exe, comm, verdict, usec);
		fflush(stdout);
	}
	return r;
}

static int on_signal(sd_bus_message *m, void *userdata, sd_bus_error *err)
{
	read_event(m, 0);
	return 0;
}

static int cmd_events(sd_bus *bus, int argc, char **argv)
{
	sd_bus_error e = SD_BUS_ERROR_NULL;
	sd_bus_message *reply = NULL;
	uint32_t n = 50;
	int follow = 0, r;
	for (int i = 0; i < argc; i++) {
		if (!strcmp(argv[i], "-f"))
			follow = 1;
		else if (!strcmp(argv[i], "-n") && i + 1 < argc)
			n = strtoul(argv[++i], NULL, 10);
	}
	if (follow) {
		r = sd_bus_match_signal(bus, NULL, BUS_NAME, BUS_PATH, BUS_IFACE, "Event", on_signal, NULL);
		if (r < 0)
			return fail("subscribe", NULL, r);
	}
	r = sd_bus_call_method(bus, BUS_NAME, BUS_PATH, BUS_IFACE, "RecentEvents", &e, &reply, "u", n);
	if (r < 0)
		return fail("RecentEvents", &e, r);
	r = sd_bus_message_enter_container(reply, 'a', "(tssuussst)");
	while (r >= 0 && read_event(reply, 1) > 0)
		;
	sd_bus_message_unref(reply);
	while (follow) {
		r = sd_bus_process(bus, NULL);
		if (r < 0)
			return fail("bus", NULL, r);
		if (r == 0 && (r = sd_bus_wait(bus, (uint64_t)-1)) < 0)
			return fail("bus", NULL, r);
	}
	return 0;
}

static int cmd_rules(sd_bus *bus)
{
	sd_bus_error e = SD_BUS_ERROR_NULL;
	sd_bus_message *reply = NULL;
	const char *id, *exe, *pat, *dec;
	int r = sd_bus_call_method(bus, BUS_NAME, BUS_PATH, BUS_IFACE, "ListRules", &e, &reply, "");
	if (r < 0)
		return fail("ListRules", &e, r);
	r = sd_bus_message_enter_container(reply, 'a', "(ssss)");
	while (r >= 0 && sd_bus_message_read(reply, "(ssss)", &id, &exe, &pat, &dec) > 0)
		printf("%s %-5s %-32s %s\n", id, dec, pat, exe);
	sd_bus_message_unref(reply);
	return 0;
}

static int simple(sd_bus *bus, const char *method, const char *in, const char *out, ...)
{
	sd_bus_error e = SD_BUS_ERROR_NULL;
	sd_bus_message *m = NULL, *reply = NULL;
	va_list ap;
	int r = sd_bus_message_new_method_call(bus, &m, BUS_NAME, BUS_PATH, BUS_IFACE, method);
	if (r >= 0)
		r = sd_bus_message_set_allow_interactive_authorization(m, 1);
	va_start(ap, out);
	if (r >= 0 && *in)
		r = sd_bus_message_appendv(m, in, ap);
	va_end(ap);
	if (r >= 0)
		r = sd_bus_call(bus, m, 120 * 1000000ull, &e, &reply);
	sd_bus_message_unref(m);
	if (r < 0)
		return fail(method, &e, r);
	if (*out) {
		const char *s;
		if (sd_bus_message_read(reply, "s", &s) > 0)
			puts(s);
	}
	sd_bus_message_unref(reply);
	return 0;
}

int main(int argc, char **argv)
{
	sd_bus *bus = NULL;
	const char *addr = NULL;
	int i = 1, r;
	if (argc > 2 && !strcmp(argv[1], "--bus-address")) {
		addr = argv[2];
		i = 3;
	}
	if (i >= argc) {
		usage();
		return 2;
	}
	if (addr) {
		r = sd_bus_new(&bus);
		if (r >= 0)
			r = sd_bus_set_address(bus, addr);
		if (r >= 0)
			r = sd_bus_set_bus_client(bus, 1);
		if (r >= 0)
			r = sd_bus_start(bus);
	} else {
		r = sd_bus_open_system(&bus);
	}
	if (r < 0)
		return fail("connect", NULL, r);
	const char *cmd = argv[i++];
	int rest = argc - i;
	if (!strcmp(cmd, "mode") && rest == 0)
		r = simple(bus, "GetMode", "", "s");
	else if (!strcmp(cmd, "mode") && rest == 1)
		r = simple(bus, "SetMode", "s", "", argv[i]);
	else if (!strcmp(cmd, "target") && rest == 0)
		r = simple(bus, "GetTarget", "", "s");
	else if (!strcmp(cmd, "rules") && rest == 0)
		r = cmd_rules(bus);
	else if ((!strcmp(cmd, "allow") || !strcmp(cmd, "deny")) && rest == 2)
		r = simple(bus, "AddRule", "sss", "s", argv[i], argv[i + 1], cmd);
	else if (!strcmp(cmd, "rm") && rest == 1)
		r = simple(bus, "RemoveRule", "s", "", argv[i]);
	else if (!strcmp(cmd, "events"))
		r = cmd_events(bus, rest, argv + i);
	else {
		usage();
		r = 2;
	}
	sd_bus_flush_close_unref(bus);
	return r;
}
