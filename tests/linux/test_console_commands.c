#include "av_console_commands.h"
#include "test_harness.h"

static int test_parses_control_commands(void)
{
    av_console_command_t command;

    TEST_ASSERT_TRUE(av_console_parse_command("buzzer on\n", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_BUZZER);
    TEST_ASSERT_TRUE(command.value.buzzer_enabled);

    TEST_ASSERT_TRUE(av_console_parse_command("  buzzer off  ", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_BUZZER);
    TEST_ASSERT_TRUE(!command.value.buzzer_enabled);

    TEST_ASSERT_TRUE(av_console_parse_command("mode auto", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_MODE);
    TEST_ASSERT_TRUE(command.value.mode == AV_MODE_AUTO);

    TEST_ASSERT_TRUE(av_console_parse_command("mode manual", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_MODE);
    TEST_ASSERT_TRUE(command.value.mode == AV_MODE_MANUAL);

    TEST_ASSERT_TRUE(av_console_parse_command("threshold 330", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_THRESHOLD);
    TEST_ASSERT_TRUE(command.value.threshold_x10 == 330);

    TEST_ASSERT_TRUE(av_console_parse_command("quit", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_QUIT);
    return EXIT_SUCCESS;
}

static int test_rejects_ambiguous_or_invalid_commands(void)
{
    av_console_command_t command = {.type = AV_CONSOLE_COMMAND_QUIT};

    TEST_ASSERT_TRUE(!av_console_parse_command("", &command));
    TEST_ASSERT_TRUE(command.type == AV_CONSOLE_COMMAND_NONE);
    TEST_ASSERT_TRUE(!av_console_parse_command("buzzer", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("buzzer on now", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("mode AUTO", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("threshold 199", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("threshold 801", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("threshold abc", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("quit now", &command));
    TEST_ASSERT_TRUE(!av_console_parse_command(NULL, &command));
    TEST_ASSERT_TRUE(!av_console_parse_command("quit", NULL));
    return EXIT_SUCCESS;
}

int main(void)
{
    if(test_parses_control_commands() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    if(test_rejects_ambiguous_or_invalid_commands() != EXIT_SUCCESS) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
