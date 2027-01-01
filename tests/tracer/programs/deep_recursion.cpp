#include <iostream>

int dive(int n)
{
    if (n == 0) return 0;
    return 1 + dive(n - 1);
}

int main()
{
    int depth = dive(300);
    std::cout << "depth = " << depth << std::endl;
    return 0;
}