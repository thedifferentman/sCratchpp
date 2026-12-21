#include <iomanip>
#include <sstream>
#include <ctime>
int main() {
    std::istringstream input("2024-02-29 15:42:09");
    std::tm value{};
    input>>std::get_time(&value,"%Y-%m-%d %H:%M:%S");
    if (input.fail() || value.tm_year!=124 || value.tm_mon!=1 || value.tm_mday!=29) return 1;
    std::ostringstream output;
    output<<std::put_time(&value,"%Y-%m-%d %H:%M:%S");
    return output.str()=="2024-02-29 15:42:09" ? 0 : 2;
}
