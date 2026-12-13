#include <micula/dialog.h>

#include <vector>

using namespace micula;

int main() {
    std::vector<int> results;
    Dialog confirm(L"Confirm");
    confirm.AddButton(L"OK", 1, ButtonStyle::Accent);
    confirm.onResult = [&](int result) { results.push_back(result); };
    confirm.buttons.front()->OnClick();
    if (results != std::vector<int>{1}) return 1;
    confirm.Pick(0);
    if (results != std::vector<int>{1}) return 2;

    Dialog dismiss(L"Dismiss");
    dismiss.cancelResult = -1;
    dismiss.onResult = [&](int result) { results.push_back(result); };
    dismiss.Close();
    dismiss.Close();
    if (results != std::vector<int>{1, -1}) return 3;
}
