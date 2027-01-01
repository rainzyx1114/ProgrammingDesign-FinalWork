#include <iostream>

struct Node {
    int value;
    Node* next;
};

int main()
{
    Node a{1, nullptr};
    Node b{2, &a};
    a.next = &b;
    std::cout << "cycle ok" << std::endl;
    return 0;
}