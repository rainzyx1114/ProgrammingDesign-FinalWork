#include <iostream>

struct Node {
    int value;
    Node* left;
    Node* right;
};

Node* insert(Node* root, int v)
{
    if (root == nullptr) {
        Node* n = new Node{v, nullptr, nullptr};
        return n;
    }
    if (v < root->value) root->left = insert(root->left, v);
    else root->right = insert(root->right, v);
    return root;
}

void inorder(Node* root)
{
    if (root == nullptr) return;
    inorder(root->left);
    std::cout << root->value << " ";
    inorder(root->right);
}

int main()
{
    Node* root = nullptr;
    const int values[] = {5, 3, 8, 1, 4, 7, 9};
    for (int v : values) root = insert(root, v);
    inorder(root);
    std::cout << std::endl;
    return 0;
}