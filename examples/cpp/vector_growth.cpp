#include <iostream>
#include <vector>

int main()
{
    std::vector<int> nums;
    for (int i = 0; i < 12; ++i) {
        nums.push_back(i * i);
    }
    int total = 0;
    for (int x : nums) total += x;
    std::cout << "size = " << nums.size() << std::endl;
    std::cout << "total = " << total << std::endl;
    return 0;
}