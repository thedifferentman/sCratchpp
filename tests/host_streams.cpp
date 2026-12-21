#include <iostream>
#include <sstream>
#include <iomanip>
#include <limits>
#include <string>

int main() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);
    int n=0;
    long long ll=0;
    unsigned u=0;
    bool b=false;
    double x=0;
    char c=0;
    std::string word, line;
    if(!(std::cin>>n>>ll>>std::hex>>u>>std::boolalpha>>b>>x>>c>>word)) return 1;
    if(n!=-12 || ll!=9223372036854775807LL || u!=255 || !b || x!=1.25 || c!='A' || word!="test")return 2;
    std::getline(std::cin>>std::ws,line);
    if(line!=u8"\u4e2d\u6587 line")return 3;
    std::cout<<std::setfill('0')<<std::setw(5)<<42<<' '<<std::hex<<std::uppercase<<u<<' '
             <<std::fixed<<std::setprecision(2)<<x<<' '<<std::boolalpha<<b<<' '<<std::dec<<ll<<'\n';
    std::cout<<std::quoted(line)<<std::endl;
    std::cerr<<"error\n";
    std::clog<<"log\n";
    std::cin>>std::dec>>n;
    if(!std::cin.fail() || std::cin.bad()) return 4;
    std::cin.clear();
    std::cin.ignore(std::numeric_limits<std::streamsize>::max(),'\n');
    if(std::cin.peek()!='X'||std::cin.get()!='X')return 5;
    std::cin.unget();
    char text[8]={};
    std::cin.read(text,3);
    if(std::cin.gcount()!=3 || std::string(text)!="XYZ")return 6;
    std::cin.getline(text,8);
    if(std::string(text)!="abc" || std::cin.gcount()!=4)return 7;
    if(!(std::cin>>text) || std::string(text)!="end")return 8;
    if(std::cin>>n || !std::cin.eof())return 9;
    std::cout.write("ok!",2).put('\n').flush();
    return 0;
}
