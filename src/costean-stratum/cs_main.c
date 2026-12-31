/* costean-stratum main: listener + one forked session per cgminer
 * connection. Author: Costean OS. */
#define _GNU_SOURCE
#include "cs.h"
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

struct cs_opts g_opt = { .listen_host = "127.0.0.1", .cafile = "/etc/costean/cacert.pem", .max_children = 4 };

static volatile sig_atomic_t g_children = 0, g_stop = 0;

static void on_chld(int sig)
{
	(void)sig;
	int e = errno;
	while (waitpid(-1, NULL, WNOHANG) > 0)
		if (g_children > 0)
			g_children--;
	errno = e;
}

static void on_term(int sig)
{
	(void)sig;
	g_stop = 1;
}

static void usage(void)
{
	fprintf(stderr,
		"costean-stratum " CS_VERSION " (Costean OS)\n"
		"usage: costean-stratum tls|sv2 --listen PORT --upstream HOST:PORT [options]\n"
		"  --cafile FILE      CA bundle (default /etc/costean/cacert.pem)\n"
		"  --insecure         TLS: do not verify the pool certificate\n"
		"  --sni NAME         TLS: name to send and verify (default upstream host)\n"
		"  --authority KEY    SV2: pool authority public key (base58check)\n"
		"  --user NAME        SV2: user identity for the mining channel\n"
		"  --hashrate H/S     SV2: nominal hash rate (default 2.2e9)\n"
		"  --status FILE      write key=value status here\n"
		"  --label NAME       log label\n"
		"  --check            connect once, report, and exit (no listener)\n"
		"       costean-stratum selftest\n");
}

static int split_hostport(const char *s, const char **host, int *port)
{
	static char buf[256];
	snprintf(buf, sizeof buf, "%s", s);
	char *c = strrchr(buf, ':');
	if (!c)
		return -1;
	*c = 0;
	*port = atoi(c + 1);
	*host = buf;
	if (buf[0] == '[') { /* [v6]:port */
		size_t l = strlen(buf);
		if (l > 2 && buf[l - 1] == ']') {
			buf[l - 1] = 0;
			*host = buf + 1;
		}
	}
	return (*port > 0 && *port < 65536 && **host) ? 0 : -1;
}

int main(int argc, char **argv)
{
	int check = 0;
	if (argc < 2) {
		usage();
		return 2;
	}
	g_opt.mode = argv[1];
	if (!strcmp(g_opt.mode, "selftest"))
		return cs_sv2_selftest();
	if (!strcmp(g_opt.mode, "--version") || !strcmp(g_opt.mode, "version")) {
		printf("costean-stratum %s\n", CS_VERSION);
		return 0;
	}
	if (strcmp(g_opt.mode, "tls") && strcmp(g_opt.mode, "sv2")) {
		usage();
		return 2;
	}
	for (int i = 2; i < argc; i++) {
		const char *a = argv[i];
		const char *v = (i + 1 < argc) ? argv[i + 1] : NULL;
#define TAKE() do { if (!v) { usage(); return 2; } i++; } while (0)
		if (!strcmp(a, "--listen")) { TAKE(); g_opt.listen_port = atoi(v); }
		else if (!strcmp(a, "--upstream")) {
			TAKE();
			if (split_hostport(v, &g_opt.up_host, &g_opt.up_port) < 0) { fprintf(stderr, "bad --upstream\n"); return 2; }
			g_opt.up_host = strdup(g_opt.up_host);
		}
		else if (!strcmp(a, "--cafile")) { TAKE(); g_opt.cafile = v; }
		else if (!strcmp(a, "--insecure")) g_opt.insecure = 1;
		else if (!strcmp(a, "--sni")) { TAKE(); g_opt.sni = v; }
		else if (!strcmp(a, "--authority")) { TAKE(); g_opt.authority = v; }
		else if (!strcmp(a, "--user")) { TAKE(); g_opt.user = v; }
		else if (!strcmp(a, "--hashrate")) { TAKE(); g_opt.hashrate = atof(v); }
		else if (!strcmp(a, "--status")) { TAKE(); g_opt.status_path = v; }
		else if (!strcmp(a, "--label")) { TAKE(); g_opt.label = v; }
		else if (!strcmp(a, "--check")) check = 1;
		else { usage(); return 2; }
	}
	if (!g_opt.up_host || (!check && g_opt.listen_port <= 0)) {
		usage();
		return 2;
	}
	signal(SIGPIPE, SIG_IGN);
	/* Own process group, so stopping only ever signals our own sessions
	 * (never the init script or monitor that started us). */
	setpgid(0, 0);

	if (check) {
		int sv[2];
		if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0)
			return 1;
		close(sv[1]); /* session ends right after the handshake */
		int r = !strcmp(g_opt.mode, "tls") ? cs_tls_session(sv[0]) : cs_sv2_session(sv[0]);
		return r;
	}

	int lfd = cs_listen(g_opt.listen_host, g_opt.listen_port);
	if (lfd < 0) {
		cs_log("cannot listen on %s:%d: %s", g_opt.listen_host, g_opt.listen_port, strerror(errno));
		cs_status("listen_error", strerror(errno));
		return 1;
	}
	struct sigaction sa;
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = on_chld;
	sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;
	sigaction(SIGCHLD, &sa, NULL);
	sa.sa_handler = on_term;
	sa.sa_flags = 0;
	sigaction(SIGTERM, &sa, NULL);
	sigaction(SIGINT, &sa, NULL);

	char up[300], pid[16];
	snprintf(up, sizeof up, "%s:%d", g_opt.up_host, g_opt.up_port);
	snprintf(pid, sizeof pid, "%d", (int)getpid());
	cs_status_kv("pid", pid);
	cs_status_kv("mode", g_opt.mode);
	cs_status_kv("upstream", up);
	cs_status_kv("verify", !strcmp(g_opt.mode, "tls") ? (g_opt.insecure ? "off" : "on") : "authority-key");
	cs_status("listening", "waiting for cgminer");
	cs_log("listening on %s:%d -> %s (%s)", g_opt.listen_host, g_opt.listen_port, up, g_opt.mode);

	while (!g_stop) {
		int dfd = accept(lfd, NULL, NULL);
		if (dfd < 0) {
			if (errno == EINTR)
				continue;
			cs_log("accept: %s", strerror(errno));
			sleep(1);
			continue;
		}
		if (g_children >= g_opt.max_children) {
			cs_log("too many sessions, refusing");
			close(dfd);
			continue;
		}
		pid_t p = fork();
		if (p == 0) {
			close(lfd);
			signal(SIGCHLD, SIG_DFL);
			signal(SIGTERM, SIG_DFL);
			int r = !strcmp(g_opt.mode, "tls") ? cs_tls_session(dfd) : cs_sv2_session(dfd);
			_exit(r);
		}
		if (p > 0)
			g_children++;
		close(dfd);
	}
	cs_log("stopping");
	cs_status("stopped", "stopped");
	signal(SIGTERM, SIG_IGN);
	if (getpgrp() == getpid())
		kill(-getpid(), SIGTERM);
	return 0;
}
