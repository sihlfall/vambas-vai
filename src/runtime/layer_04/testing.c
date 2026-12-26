#include "testing.h"
#include "command.h"
#include "../layer_03/com_dispatch.h"

int32_t vbv_test_main(
    int32_t argc, char **argv, int32_t count, const VbaTestSuite *suites
) {
    /* Preserve program/command startup before the runner validates arguments. */
    vbv_program_start();
    vbv_command_init(argc, argv);
    return vbvrt_test_run(argc, argv, count, suites);
}
