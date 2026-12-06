#include "../FirmwareVersion.h"
#include <cassert>
#include <initializer_list>

int main() {
    FirmwareVersion left;
    FirmwareVersion right;
    for (const char* invalid : {"", "v1.2.3", "release-v1.2", "release-v1.2.3-rc1",
                                "release-v01.2.3", "release-v1.02.3", "release-v1.2.03",
                                "release-v1.2.3.4", "release-v1.2.3/other"}) {
        assert(!parseFirmwareVersion(invalid, left));
    }
    assert(!parseFirmwareVersion(nullptr, left));
    assert(parseFirmwareVersion("release-v1.2.3", left));
    assert(parseFirmwareVersion("release-v1.2.3", right));
    assert(compareFirmwareVersions(left, right) == 0);
    assert(parseFirmwareVersion("release-v1.2.10", right));
    assert(compareFirmwareVersions(left, right) < 0);
    assert(parseFirmwareVersion("release-v1.10.0", left));
    assert(compareFirmwareVersions(left, right) > 0);
    assert(parseFirmwareVersion("release-v100000000000000000000.0.0", right));
    assert(compareFirmwareVersions(left, right) < 0);
    assert(parseFirmwareVersion("release-v0.0.0", left));
    assert(compareFirmwareVersions(left, right) < 0);
}
