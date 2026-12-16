#pragma once

#include <cstdint>

namespace NativeUpscaler {
// Owned by the work queue mutex. A PREP only lends its next send to the
// tracker while the worker is idle. Any intervening work revokes the loan.
class PssrGo {
public:
	void Arm(uint64_t id, int fd) {
		m_id = id;
		m_fd = fd;
	}
	void Clear() { m_id = 0; }

	template<class Send>
	bool Complete(uint64_t id, bool reached, int fd, bool eligible, Send send) {
		const bool match = reached && eligible && id != 0 && id == m_id && fd >= 0 && fd == m_fd;
		Clear();
		return match && send(fd);
	}

private:
	uint64_t m_id = 0;
	int      m_fd = -1;
};
} // namespace NativeUpscaler
