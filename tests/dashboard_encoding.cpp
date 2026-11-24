#include "../DashboardEncoding.h"
#include <cassert>

int main() {
    assert(acceptsGzip("gzip, deflate, br"));
    assert(acceptsGzip("br, GZip; q=0.5"));
    assert(acceptsGzip("gzip;q=1.000"));
    assert(acceptsGzip("gzip; q = 0.001"));
    assert(!acceptsGzip(""));
    assert(!acceptsGzip("deflate, br"));
    assert(!acceptsGzip("x-gzip"));
    assert(!acceptsGzip("gzip;q=0"));
    assert(!acceptsGzip("gzip; q=0.000"));
    assert(!acceptsGzip("gzip;q=1.001"));
    assert(!acceptsGzip("gzip;q=0.5oops"));
    assert(!acceptsGzip("gzip;q=0.0001"));
}
