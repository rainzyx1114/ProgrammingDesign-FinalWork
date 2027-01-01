#include <iostream>
#include <vector>

int main()
{
    std::vector<int> big(5000);
    std::cout << "len = " << big.size() << std::endl;
    return 0;
}