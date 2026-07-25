#include "serial_comm.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <time.h>
#include <stdlib.h>

static int serial_fd = -1;
static bool serial_online = false;
static time_t last_rx_time = 0;

static char rx_line[256];
static int rx_len = 0;

static speed_t baudrate_to_speed(int baudrate)
{
    switch(baudrate) {
        case 9600:
            return B9600;
        case 19200:
            return B19200;
        case 38400:
            return B38400;
        case 57600:
            return B57600;
        case 115200:
        default:
            return B115200;
    }
}

static bool get_int_field(const char * line, const char * key, int * value)
{
    const char * p = strstr(line, key);

    if(p == NULL) {
        return false;
    }

    p += strlen(key);

    if(*p != '=') {
        return false;
    }

    p++;

    *value = atoi(p);

    return true;
}

static bool get_float_field(const char * line, const char * key, float * value)
{
    const char * p = strstr(line, key);

    if(p == NULL) {
        return false;
    }

    p += strlen(key);

    if(*p != '=') {
        return false;
    }

    p++;

    *value = (float)atof(p);

    return true;
}

static bool parse_data_payload(const char * payload, serial_data_t * data)
{
    float temp = 0.0f;
    int light = 0;
    int key = 0;
    int adc0 = 0;
    int adc1 = 0;
    int alarm = 0;
    int mode = 1;
    int threshold_x10 = 330;

    bool ok_temp = get_float_field(payload, "TEMP", &temp);
    bool ok_light = get_int_field(payload, "LIGHT", &light);
    bool ok_key = get_int_field(payload, "KEY", &key);

    bool ok_adc0 = get_int_field(payload, "ADC0", &adc0);
    bool ok_adc1 = get_int_field(payload, "ADC1", &adc1);
    bool ok_alarm = get_int_field(payload, "ALARM", &alarm);
    bool ok_mode = get_int_field(payload, "MODE", &mode);
    bool ok_th = get_int_field(payload, "TH", &threshold_x10);

    if(!ok_temp || !ok_light || !ok_key) {
        return false;
    }

    data->ext_temp = temp;
    data->light = light;
    data->key = key;
    data->adc0 = ok_adc0 ? adc0 : light;
    data->adc1 = ok_adc1 ? adc1 : 0;
    data->alarm = ok_alarm ? alarm : 0;
    data->mode = ok_mode ? mode : 1;
    data->threshold_x10 = ok_th ? threshold_x10 : 330;
    data->online = true;

    serial_online = true;
    last_rx_time = time(NULL);

    printf("STM32 data ok: TEMP=%.1f LIGHT=%d KEY=%d ADC0=%d ADC1=%d ALARM=%d MODE=%d TH=%d\n",
           data->ext_temp,
           data->light,
           data->key,
           data->adc0,
           data->adc1,
           data->alarm,
           data->mode,
           data->threshold_x10);
    fflush(stdout);

    return true;
}

static int hex_char_to_value(char c)
{
    if(c >= '0' && c <= '9') {
        return c - '0';
    }

    if(c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }

    if(c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }

    return -1;
}

static int parse_hex_byte(const char * p)
{
    int high = hex_char_to_value(p[0]);
    int low = hex_char_to_value(p[1]);

    if(high < 0 || low < 0) {
        return -1;
    }

    return (high << 4) | low;
}

static unsigned char calc_xor_checksum_len(const char * data, int len)
{
    unsigned char checksum = 0;

    for(int i = 0; i < len; i++) {
        checksum ^= (unsigned char)data[i];
    }

    return checksum;
}

static bool parse_frame_line(const char * line, serial_data_t * data)
{
    const char * star = strchr(line, '*');

    if(star == NULL) {
        printf("STM32 frame error: no star [%s]\n", line);
        fflush(stdout);
        return false;
    }

    int body_len = star - line - 1;

    if(body_len <= 0 || body_len >= 200) {
        printf("STM32 frame error: bad body length [%s]\n", line);
        fflush(stdout);
        return false;
    }

    int recv_checksum = parse_hex_byte(star + 1);

    if(recv_checksum < 0) {
        printf("STM32 frame error: bad checksum hex [%s]\n", line);
        fflush(stdout);
        return false;
    }

    unsigned char calc_checksum = calc_xor_checksum_len(line + 1, body_len);

    if(calc_checksum != (unsigned char)recv_checksum) {
        printf("STM32 frame error: checksum mismatch recv=%02X calc=%02X line=[%s]\n",
               recv_checksum,
               calc_checksum,
               line);
        fflush(stdout);
        return false;
    }

    char body[200];

    memcpy(body, line + 1, body_len);
    body[body_len] = '\0';

    if(strncmp(body, "DATA,", 5) == 0) {
        return parse_data_payload(body + 5, data);
    }

    if(strncmp(body, "CMD,", 4) == 0) {
        printf("STM32 cmd frame ignored: [%s]\n", body);
        fflush(stdout);
        return false;
    }

    printf("STM32 unknown frame type: [%s]\n", body);
    fflush(stdout);

    return false;
}

static bool parse_line(const char * line, serial_data_t * data)
{
    if(line == NULL || data == NULL) {
        return false;
    }

    if(line[0] == '\0') {
        return false;
    }

    printf("STM32 raw line: [%s]\n", line);
    fflush(stdout);

    if(strncmp(line, "ACK:OK,", 7) == 0) {
        printf("STM32 ack ok: [%s]\n", line);
        fflush(stdout);
        return false;
    }

    if(strncmp(line, "ACK:ERR,", 8) == 0) {
        printf("STM32 ack error: [%s]\n", line);
        fflush(stdout);
        return false;
    }

    if(strncmp(line, "ACK:", 4) == 0) {
        printf("STM32 ack: [%s]\n", line);
        fflush(stdout);
        return false;
    }

    /*
     * 新数据协议，预留给后面：
     * $DATA,TEMP=30.2,LIGHT=1710,KEY=0,ALARM=0*XX
     */
    if(line[0] == '$') {
        return parse_frame_line(line, data);
    }

    /*
     * 旧数据协议：
     * TEMP=30.2,LIGHT=1710,KEY=0,ADC0=1710,ADC1=2000,ALARM=0
     */
    if(strncmp(line, "TEMP=", 5) == 0) {
        return parse_data_payload(line, data);
    }

    printf("STM32 non-data line ignored: [%s]\n", line);
    fflush(stdout);

    return false;
}

bool serial_comm_init(const char * dev, int baudrate)
{
    if(dev == NULL) {
        return false;
    }

    serial_fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK);

    if(serial_fd < 0) {
        perror("open serial failed");
        serial_online = false;
        return false;
    }

    struct termios tty;

    memset(&tty, 0, sizeof(tty));

    if(tcgetattr(serial_fd, &tty) != 0) {
        perror("tcgetattr failed");
        close(serial_fd);
        serial_fd = -1;
        serial_online = false;
        return false;
    }

    cfmakeraw(&tty);

    speed_t speed = baudrate_to_speed(baudrate);

    cfsetispeed(&tty, speed);
    cfsetospeed(&tty, speed);

    tty.c_cflag |= CLOCAL;
    tty.c_cflag |= CREAD;
    tty.c_cflag &= ~PARENB;
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CSIZE;
    tty.c_cflag |= CS8;
    tty.c_cflag &= ~CRTSCTS;

    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 0;

    if(tcsetattr(serial_fd, TCSANOW, &tty) != 0) {
        perror("tcsetattr failed");
        close(serial_fd);
        serial_fd = -1;
        serial_online = false;
        return false;
    }

    tcflush(serial_fd, TCIOFLUSH);

    rx_len = 0;
    serial_online = false;
    last_rx_time = 0;

    printf("serial open ok: %s baud=%d\n", dev, baudrate);
    fflush(stdout);

    return true;
}

bool serial_comm_poll(serial_data_t * data)
{
    if(serial_fd < 0 || data == NULL) {
        return false;
    }

    char buf[128];
    int n = read(serial_fd, buf, sizeof(buf));

    if(n < 0) {
        if(errno == EAGAIN || errno == EWOULDBLOCK) {
            return false;
        }

        perror("serial read failed");
        serial_online = false;
        return false;
    }

    if(n == 0) {
        return false;
    }

    bool got_data = false;

    for(int i = 0; i < n; i++) {
        char ch = buf[i];

        if(ch == '\n') {
            rx_line[rx_len] = '\0';

            if(rx_len > 0) {
                if(parse_line(rx_line, data)) {
                    got_data = true;
                }
            }

            rx_len = 0;
        }
        else if(ch == '\r') {
            /*
             * ignore
             */
        }
        else {
            if(rx_len < (int)sizeof(rx_line) - 1) {
                rx_line[rx_len++] = ch;
            }
            else {
                rx_len = 0;
            }
        }
    }

    return got_data;
}

bool serial_comm_is_online(void)
{
    if(serial_fd < 0) {
        return false;
    }

    if(!serial_online) {
        return false;
    }

    time_t now = time(NULL);

    if(last_rx_time == 0) {
        return false;
    }

    if(now - last_rx_time > 3) {
        return false;
    }

    return true;
}

bool serial_comm_send_line(const char * line)
{
    if(serial_fd < 0 || line == NULL) {
        return false;
    }

    char buf[128];

    snprintf(buf, sizeof(buf), "%s\r\n", line);

    int len = strlen(buf);
    int n = write(serial_fd, buf, len);

    if(n != len) {
        perror("serial write failed");
        return false;
    }

    printf("STM32 command send: %s", buf);
    fflush(stdout);

    return true;
}

static unsigned char calc_xor_checksum(const char * data)
{
    unsigned char checksum = 0;

    if(data == NULL) {
        return 0;
    }

    while(*data) {
        checksum ^= (unsigned char)(*data);
        data++;
    }

    return checksum;
}

static bool serial_comm_send_frame(const char * frame_type, const char * payload)
{
    if(serial_fd < 0 || frame_type == NULL || payload == NULL) {
        return false;
    }

    char body[128];
    char frame[160];

    snprintf(body, sizeof(body), "%s,%s", frame_type, payload);

    unsigned char checksum = calc_xor_checksum(body);

    snprintf(frame, sizeof(frame), "$%s*%02X\r\n", body, checksum);

    int len = strlen(frame);
    int n = write(serial_fd, frame, len);

    if(n != len) {
        perror("serial frame write failed");
        return false;
    }

    printf("STM32 frame send: %s", frame);
    fflush(stdout);

    return true;
}

bool serial_comm_set_buzzer(int on)
{
    if(on) {
        return serial_comm_send_frame("CMD", "BUZZER=1");
    } else {
        return serial_comm_send_frame("CMD", "BUZZER=0");
    }
}

bool serial_comm_set_mode_auto(int auto_mode)
{
    if(auto_mode) {
        return serial_comm_send_frame("CMD", "MODE=AUTO");
    } else {
        return serial_comm_send_frame("CMD", "MODE=MANUAL");
    }
}

bool serial_comm_set_temp_threshold_x10(int threshold_x10)
{
    char payload[64];

    snprintf(payload, sizeof(payload), "TEMP_TH=%d", threshold_x10);

    return serial_comm_send_frame("CMD", payload);
}
