#include <iostream>

struct Node {
    int value;
    Node* next;
};

void printList(Node* head)
{
    for (Node* p = head; p != nullptr; p = p->next)
        std::cout << p->value << " ";
    std::cout << std::endl;
}

int main()
{
    Node* head = nullptr;
    for (int i = 5; i >= 1; --i) {
        Node* n = new Node{i, head};
        head = n;
    }
    printList(head);

    Node* prev = nullptr;
    Node* cur = head;
    while (cur != nullptr) {
        Node* next = cur->next;
        cur->next = prev;
        prev = cur;
        cur = next;
    }
    head = prev;
    printList(head);
    return 0;
}