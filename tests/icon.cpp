#include "view.h"
int main(int argc, char **argv) {
    QApplication app(argc, argv);
    auto b = brand();
    for (int n : {16, 24, 32, 48, 64, 128, 256})
        b.pixmap(n, n).save(QString("build/i%1.png").arg(n));
    return 0;
}
