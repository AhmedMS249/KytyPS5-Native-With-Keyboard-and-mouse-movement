#include "graphics/native_gpu/upscaler/pssrGo.h"
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <sys/socket.h>
#include <unistd.h>

int main(int argc, char** argv) {
	NativeUpscaler::PssrGo go;
	int sends = 0;
	auto send = [&](int fd) { assert(fd == 5); ++sends; return true; };
	for (int failure = 0; failure < 5; ++failure) {
		go.Arm(65, 5);
		if (failure == 0) go.Clear();
		assert(!go.Complete(failure == 1 ? 1 : 65, failure != 2, failure == 3 ? 6 : 5, failure != 4, send));
		assert(!go.Complete(65, true, 5, true, send));
	}
	go.Arm(65, 5);
	assert(!go.Complete(65, true, 5, true, [](int) { return false; }));
	assert(!go.Complete(65, true, 5, true, send));
	go.Arm(65, 5);
	assert(go.Complete(65, true, 5, true, send));
	assert(!go.Complete(65, true, 5, true, send));
	assert(sends == 1);

	// An unavailable nonblocking send does not consume the worker's PREP.
	for (bool full: {false, true}) {
		int deliveries = 0;
		go.Arm(66, 5);
		const bool sent = go.Complete(66, true, 5, true, [&](int) {
			if (full) { errno = EAGAIN; return false; }
			++deliveries;
			return true;
		});
		assert(sent != full);
		if (!sent) ++deliveries;
		assert(deliveries == 1 && !go.Complete(66, true, 5, true, send));
	}
	if (argc == 1) return 0;
	assert(argc == 2 && std::strcmp(argv[1], "--socket") == 0);
	// A full SEQPACKET queue must leave delivery to the worker. Check
	// that neither a partial message nor a second copy survives the retry.
	int fd[2];
	assert(socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_NONBLOCK, 0, fd) == 0);
	uint64_t packet[2] = {0, 0};
	auto deliver = [&](int sock) {
		return ::send(sock, packet, sizeof(packet), MSG_NOSIGNAL | MSG_DONTWAIT) == sizeof(packet);
	};
	int queued = 0;
	while (deliver(fd[0])) { ++queued; assert(queued < 65536); }
	if (!queued) { std::perror("SEQPACKET send"); return 1; }
	assert(queued > 0 && errno == EAGAIN);
	packet[1] = 66;
	go.Arm(66, fd[0]);
	assert(!go.Complete(66, true, fd[0], true, deliver) && errno == EAGAIN);
	uint64_t reply[2];
	for (int i = 0; i < queued; ++i) {
		assert(recv(fd[1], reply, sizeof(reply), 0) == sizeof(reply) && reply[1] == 0);
	}
	assert(deliver(fd[0])); // worker
	assert(!go.Complete(66, true, fd[0], true, deliver));
	packet[1] = 67;
	go.Arm(67, fd[0]);
	assert(go.Complete(67, true, fd[0], true, deliver));
	for (unsigned id = 66; id <= 67; ++id) {
		assert(recv(fd[1], reply, sizeof(reply), 0) == sizeof(reply) && reply[1] == id);
	}
	assert(recv(fd[1], reply, sizeof(reply), 0) < 0 && errno == EAGAIN);
	close(fd[0]);
	close(fd[1]);
}
