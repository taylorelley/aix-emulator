// libc++/libc++abi/libunwind (static, LLVM 18.1.8): containers, exceptions via
// traceback-table unwinding, shared_ptr, std::thread + std::mutex, iostreams.
#include <iostream>
#include <map>
#include <string>
#include <vector>
#include <stdexcept>
#include <memory>
#include <thread>
#include <mutex>
#include <algorithm>
#include <sstream>
struct E : std::runtime_error { using std::runtime_error::runtime_error; };
static int thrower(int n) { if (n > 3) throw E("too big: " + std::to_string(n)); return n * 2; }
int main(int argc, char **argv) {
    std::map<std::string, int> m{{"one", 1}, {"two", 2}};
    std::vector<int> v{5, 3, 9, 1};
    std::sort(v.begin(), v.end());
    int caught = 0;
    try { thrower(argc + 10); } catch (const E &e) { caught = 1; std::cout << "caught: " << e.what() << "\n"; }
    try { std::vector<int>().at(3); } catch (const std::out_of_range &) { caught++; }
    auto p = std::make_shared<std::string>("shared");
    std::mutex mu; int counter = 0;
    std::vector<std::thread> ts;
    for (int i = 0; i < 4; i++) ts.emplace_back([&] { for (int j = 0; j < 1000; j++) { std::lock_guard<std::mutex> g(mu); counter++; } });
    for (auto &t : ts) t.join();
    std::ostringstream os; os << v[0] << v[3] << m["two"] << *p;
    bool ok = caught == 2 && counter == 4000 && os.str() == "192shared";
    std::cout << (ok ? "OK" : "FAIL") << " c++ (" << os.str() << ", counter=" << counter << ")" << std::endl;
    return ok ? 0 : 1;
}
