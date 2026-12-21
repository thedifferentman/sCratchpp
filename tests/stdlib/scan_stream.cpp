#include <cstdio>
#include <cstring>
static const char* input="12,34  hello\n1234xyz\n";
extern "C" int __scrpp_io_read(unsigned char* p,size_t count) {
    if (!*input || !count) return 0;
    *p=*input++;
    return 1;
}
int main() {
    int a=0,b=0;
    char text[16]{};
    if (std::scanf("%d",&a)!=1 || a!=12 || std::getchar()!=',') return 1;
    if (std::fscanf(stdin,"%d %5s",&b,text)!=2 || b!=34 || std::strcmp(text,"hello")) return 2;
    if (std::scanf("%2d%2d",&a,&b)!=2 || a!=12 || b!=34) return 3;
    if (std::scanf("%d",&a)!=0 || std::getchar()!='x') return 4;
    if (std::scanf("%2c",text)!=1 || text[0]!='y' || text[1]!='z') return 5;
    if (std::scanf("%d",&a)!=EOF || !std::feof(stdin)) return 6;
    return 0;
}
