// TEST HELPER: HOLD AN EXCLUSIVE HANDLE ON A FILE FOR DELETION TESTS
#include <windows.h>

int main(int argc, char** argv) {
    if (argc > 1) {
        HANDLE handle = CreateFileA(argv[1], GENERIC_READ, 0, nullptr,
                                    OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        (void)handle;
    }
    Sleep(60000);
    return 0;
}
