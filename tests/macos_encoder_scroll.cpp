#include "platform/macos/encoder_scroll.h"
#include <iostream>
#include <stdexcept>

void check(bool value, const char *why) {
    if (!value) throw std::runtime_error(why);
}
int main() {
    try {
        x32::EncoderScroll scroll;
        double time = 0;
        auto turn = [&](double delta, bool precise = true, int target = 1,
                        bool began = false, bool momentum = false) {
            time += 0.01;
            return scroll.steps(target, delta, precise, time, began, momentum);
        };
        int total = 0;
        for (int i = 0; i < 100; ++i) total += turn(0.5);
        check(total == 2, "tiny trackpad events accumulate without a forced step");
        check(turn(10) == 1, "fractional movement is preserved");
        check(turn(-20) == -1, "reverse movement responds immediately");
        check(turn(15) == 0 && turn(5, true, 2) == 0, "no remainder transfer between encoders");
        check(turn(15, true, 2, true) == 0, "new gesture clears remainder");
        time += 1;
        check(turn(5, true, 2) == 0, "idle clears remainder");
        check(turn(100, true, 2, false, true) == 0, "momentum never turns an encoder");
        check(turn(15, true, 2) == 0, "momentum clears remainder");
        check(turn(1, true, -1) == 0 && turn(5, true, 2) == 0, "leaving controls clears remainder");
        check(turn(8, false) == 1 && turn(-8, false) == -1, "accelerated mouse events give one step");
        check(turn(0, false) == 0, "horizontal scrolling does not turn encoders");
        scroll.reset();
        check(turn(60) == 3, "continuous trackpad movement retains proportional steps");
        for (bool inverted : {false, true}) {
            scroll.reset();
            const double upward = inverted ? -20 : 20;
            check(scroll.steps(1, upward, true, time, true, false, inverted) == 1,
                  "upward fingers increase value with either natural scrolling preference");
            check(scroll.steps(1, -upward, true, time, true, false, inverted) == -1,
                  "downward fingers decrease value with either natural scrolling preference");
            check(scroll.steps(1, 8, false, time, true, false, inverted) == 1,
                  "discrete mouse wheel retains its configured direction");
        }
        std::cout << "macOS encoder scroll passed\n";
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
