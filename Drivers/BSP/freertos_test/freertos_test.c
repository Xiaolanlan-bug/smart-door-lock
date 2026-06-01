#include "FreeRTOS.h"
#include "task.h"
#include "led.h"
#include "freertos_test.h"
#include "queue.h"
#include "semphr.h"
#include "event_groups.h"
#include "timers.h"
#include "beep.h"
#include "keyboard.h"
#include "lock.h"
#include "oled.h"
#include "password.h"
#include "w25q128.h"

//任务句柄
TaskHandle_t    keyboard_task_handle;
TaskHandle_t    password_task_handle;
TaskHandle_t    display_task_handle;
TaskHandle_t    monitor_task_handle;
TaskHandle_t    beep_task_handle;
TaskHandle_t    lock_task_handle;

//队列句柄
QueueHandle_t   password_queue;
QueueHandle_t   display_queue;
QueueHandle_t   beep_queue;
QueueHandle_t   lock_queue;

//信号量
SemaphoreHandle_t   w25q128_mutex;

//事件标志组
EventGroupHandle_t  system_event_group;

//定时器
TimerHandle_t   auto_lock_timer;

//定义消息结构
typedef struct{
    uint8_t cmd;
    uint8_t data;
} system_msg_t;

//系统状态
enum
{
    INPUT_MODE,
    MODIFY_MODE,
    SET_MODE
};

uint8_t pwd_index = 0;
static uint8_t try_times = 0;
uint8_t door_opened = 0;

//系统事件标志位
#define EVENT_PWD_CORRECT   (1 << 0)    //密码正确事件
#define EVENT_PWD_WRONG     (1 << 1)    //密码错误事件
#define EVENT_ALARM         (1 << 2)    //报警事件

//按键命令
#define CMD_KEY_INPUT       0x00

//门锁控制命令
#define CMD_LOCK_OPEN       0x01        //开锁
#define CMD_LOCK_CLOSE      0x02        //关锁

//蜂鸣器控制命令
#define CMD_BEEP_SHORT      0x03        //短鸣
#define CMD_BEEP_LONG       0x04        //长鸣

//显示控制命令
#define CMD_OLED_SHOW_INPUT 0x00        //显示“请输入密码”
#define CMD_OLED_SHOW_RIGHT 0x01        //显示“密码正确”
#define CMD_OLED_SHOW_WRONG 0x02        //显示“密码错误”
#define CMD_OLED_SHOW_NEW   0x03        //显示“请输入新密码”
#define CMD_OLED_SHOW_OLD   0x04        //显示“请输入旧密码”
#define CMD_OLED_SHOW_CHAR  0x05        //显示字符串
#define CMD_OLED_SHOW_CHANGED   0x06    //显示“密码已修改”
#define CMD_OLED_SHOW_SET   0x07        //显示“请设置密码”

void send_msg(QueueHandle_t queue, uint8_t cmd, uint8_t data)
{
    system_msg_t msg;
    
    msg.cmd = cmd;
    msg.data = data;
    xQueueSend(queue, &msg, portMAX_DELAY);
}

void keyboard_task(void *pvParams)
{
    uint8_t key_value;
    
    while(1)
    {
        //获取按键值
        key_value = keyboard_get_value();
        
        //如果有按键按下
        if(key_value != 0)
        {
            printf("按下按键：%c\r\n", key_value);
            //将按键值发送到密码队列
            send_msg(password_queue, CMD_KEY_INPUT, key_value);
        }
        //延时，降低CPU使用率
    }
}

void password_task(void *pvParams)
{
    system_msg_t rcv_msg;
    uint8_t password_mode = INPUT_MODE;
    uint8_t pwd_temp[10] = {0};
    
    //检查密码是否已设置
    if(xSemaphoreTake(w25q128_mutex, portMAX_DELAY) == pdTRUE)
    {
        w25q128_read_data(0x000000, pwd_temp, 10);
        xSemaphoreGive(w25q128_mutex);
        printf("检查密码：%s\r\n", pwd_temp);
    }
    
    if(pwd_temp[0] == '\0' || pwd_temp[0] == 0xFF)
    {
        //代表密码未设置
        send_msg(display_queue, CMD_OLED_SHOW_SET, 0);
        password_mode = SET_MODE;
    }
    else
    {
        //代表密码已设置
        send_msg(display_queue, CMD_OLED_SHOW_INPUT, 0);
    }
    
    while(1)
    {
        //等待消息
        if(xQueueReceive(password_queue, &rcv_msg, portMAX_DELAY) == pdPASS)
        {
            //判断是否是按键命令
            if(rcv_msg.cmd == CMD_KEY_INPUT)
            {
                //确认键
                if(rcv_msg.data == POUND_KEY)
                {
                    if(password_mode == SET_MODE)       //设置新密码模式
                    {
                        if(xSemaphoreTake(w25q128_mutex, portMAX_DELAY) == pdTRUE)
                        {
                            password_save();
                            xSemaphoreGive(w25q128_mutex);
                            
                            //切换界面显示
                            send_msg(display_queue, CMD_OLED_SHOW_CHANGED, 0);
                            send_msg(beep_queue, CMD_BEEP_SHORT, 0);
                            
                            vTaskDelay(1000);
                            password_mode = INPUT_MODE;
                            send_msg(display_queue, CMD_OLED_SHOW_INPUT, 0);
                        }
                    }
                    else
                    {
                        uint8_t result = FALSE;
                        if(xSemaphoreTake(w25q128_mutex, portMAX_DELAY) == pdTRUE)
                        {
                            result = password_compare();
                            xSemaphoreGive(w25q128_mutex);
                        }
                        
                        if(password_mode == INPUT_MODE)         //密码输入模式
                        {
                            if(result == TRUE)
                            {
                                //设置密码输入正确事件
                                xEventGroupSetBits(system_event_group, EVENT_PWD_CORRECT);
                                
                                //重置密码错误计数器
                                try_times = 0;
                                
                                send_msg(display_queue, CMD_OLED_SHOW_RIGHT, 0);
                                send_msg(beep_queue, CMD_BEEP_SHORT, 0);
                                
                                //开锁
                                send_msg(lock_queue, CMD_LOCK_OPEN, 0);
                                door_opened = 1;
                                
                                //启动定时器
                                xTimerStart(auto_lock_timer, 0);
                            }
                            else
                            {
                                //设置密码输入错误事件位
                                xEventGroupSetBits(system_event_group, EVENT_PWD_WRONG);
                                send_msg(display_queue, CMD_OLED_SHOW_WRONG, 0);
                                
                                try_times++;
                                if(try_times >= 3)
                                {
                                    //设置报警事件位
                                    xEventGroupSetBits(system_event_group, EVENT_ALARM);
                                    send_msg(beep_queue, CMD_BEEP_LONG, 0);
                                    try_times = 0;
                                    vTaskDelay(3500);
                                }
                                else
                                    vTaskDelay(1000);
                                
                                send_msg(display_queue, CMD_OLED_SHOW_INPUT, 0);
                            }
                        }
                        else if(password_mode == MODIFY_MODE)   //密码修改模式
                        {
                            if(result == TRUE)      //密码输入正确
                            {
                                send_msg(display_queue, CMD_OLED_SHOW_NEW, 0);
                                send_msg(beep_queue, CMD_BEEP_SHORT, 0);
                                password_mode = SET_MODE;
                            }
                            else                    //密码输入错误
                            {
                                send_msg(display_queue, CMD_OLED_SHOW_WRONG, 0);
                                password_mode = INPUT_MODE;
                                vTaskDelay(1000);
                                send_msg(display_queue, CMD_OLED_SHOW_INPUT, 0);
                            }
                        }
                    }
                    
                    password_input_clear();
                    pwd_index = 0;
                }
                //修改键
                else if(rcv_msg.data == STAR_KEY)
                {
                    password_mode = MODIFY_MODE;
                    send_msg(display_queue, CMD_OLED_SHOW_OLD, 0);
                    password_input_clear();
                    pwd_index = 0;
                }
                //数字键
                else
                {
                    if(pwd_index < 10)
                    {
                        password_set_input(rcv_msg.data);
                        pwd_index++;
                        send_msg(display_queue, CMD_OLED_SHOW_CHAR, rcv_msg.data);
                    }
                }
            }
        }
    }
}

void display_task(void *pvParams)
{
    system_msg_t rcv_msg;
    
    while(1)
    {
        if(xQueueReceive(display_queue, &rcv_msg, portMAX_DELAY) == pdPASS)
        {
            switch(rcv_msg.cmd)
            {
                case CMD_OLED_SHOW_INPUT:
                    oled_show_input();
                    break;
                
                case CMD_OLED_SHOW_RIGHT:
                    oled_show_right();
                    break;
                
                case CMD_OLED_SHOW_WRONG:
                    oled_show_wrong();
                    break;
                
                case CMD_OLED_SHOW_NEW:
                    oled_show_new();
                    break;
                
                case CMD_OLED_SHOW_OLD:
                    oled_show_old();
                    break;
                
                case CMD_OLED_SHOW_CHAR:
                    oled_show_char(20+(pwd_index - 1)*10, 4, rcv_msg.data, 16);
                    break;
                
                case CMD_OLED_SHOW_CHANGED:
                    oled_show_changed();
                    break;
                
                case CMD_OLED_SHOW_SET:
                    oled_show_set();
                    break;
                
                default:
                    break;
            }
        }
    }
}

void lock_task(void *pvParams)
{
    system_msg_t rcv_msg;
    
    while(1)
    {
        //等待门锁控制消息
        if(xQueueReceive(lock_queue, &rcv_msg, portMAX_DELAY) == pdPASS)
        {
            switch(rcv_msg.cmd)
            {
                case CMD_LOCK_OPEN:
                    printf("执行开锁\r\n");
                    lock_on();
                    break;
                
                case CMD_LOCK_CLOSE:
                    printf("执行关锁\r\n");
                    lock_off();
                    break;
                
                default:
                    break;
            }
        }
    }
}

void beep_task(void *pvParams)
{
    system_msg_t rcv_msg;
    
    while(1)
    {
        if(xQueueReceive(beep_queue, &rcv_msg, portMAX_DELAY) == pdPASS)
        {
            switch(rcv_msg.cmd)
            {
                case CMD_BEEP_SHORT:
                    printf("执行短鸣\r\n");
                    beep_on();
                    vTaskDelay(300);
                    beep_off();
                    break;
                
                case CMD_BEEP_LONG:
                    printf("执行长鸣\r\n");
                    beep_on();
                    vTaskDelay(2000);
                    beep_off();
                    break;
                
                default:
                    break;
            }
        }
    }
}

void monitor_task(void *pvParams)
{
    EventBits_t event_bits;
    
    while(1)
    {
        event_bits = xEventGroupWaitBits(
                                        system_event_group,
                                        EVENT_PWD_CORRECT | EVENT_PWD_WRONG | EVENT_ALARM,
                                        pdTRUE,
                                        pdFALSE,
                                        portMAX_DELAY);
        
        //处理密码正确事件
        if(event_bits & EVENT_PWD_CORRECT)
            printf("监控：密码验证成功\r\n");
        
        //处理密码错误事件
        if(event_bits & EVENT_PWD_WRONG)
            printf("监控：密码验证失败\r\n");
        
        //处理报警事件
        if(event_bits & EVENT_ALARM)
            printf("监控：密码验证报警\r\n");
    }
}

void auto_lock_timer_callback(TimerHandle_t xTimer)
{
    if(door_opened)
    {
        //发送关门命令
        send_msg(lock_queue, CMD_LOCK_CLOSE, 0);
        
        //更新显示
        send_msg(display_queue, CMD_OLED_SHOW_INPUT, 0);
        
        //更新门状态
        door_opened = 0;
    }
}

void freertos_test(void)
{
    //创建队列
    password_queue = xQueueCreate(10, sizeof(system_msg_t));
    display_queue = xQueueCreate(10, sizeof(system_msg_t));
    beep_queue = xQueueCreate(10, sizeof(system_msg_t));
    lock_queue = xQueueCreate(10, sizeof(system_msg_t));
    
    //互斥量
    w25q128_mutex = xSemaphoreCreateMutex();
    
    //事件标志组
    system_event_group = xEventGroupCreate();
    
    //定时器
    auto_lock_timer = xTimerCreate(
                                    "auto_lock_timer",
                                    1000,
                                    pdFALSE,
                                    NULL,
                                    auto_lock_timer_callback);
    
    //创建任务
    xTaskCreate(keyboard_task,              //任务函数指针
                "keyboard_task",            //任务名称
                128,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                1,                  //任务优先级
                &keyboard_task_handle);     //任务句柄
    
    xTaskCreate(password_task,              //任务函数指针
                "password_task",            //任务名称
                256,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                1,                  //任务优先级
                &password_task_handle);     //任务句柄
    
    xTaskCreate(display_task,              //任务函数指针
                "display_task",            //任务名称
                128,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                1,                  //任务优先级
                &display_task_handle);     //任务句柄
                
    xTaskCreate(lock_task,              //任务函数指针
                "lock_task",            //任务名称
                128,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                1,                  //任务优先级
                &lock_task_handle);     //任务句柄
                

    xTaskCreate(beep_task,              //任务函数指针
                "beep_task",            //任务名称
                128,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                1,                  //任务优先级
                &beep_task_handle);     //任务句柄

    xTaskCreate(monitor_task,              //任务函数指针
                "monitor_task",            //任务名称
                128,                //任务堆栈大小
                NULL,               //传入任务函数的参数
                2,                  //任务优先级
                &monitor_task_handle);     //任务句柄

}


