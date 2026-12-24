#include "main.h"
#include "led.h"
#include <stdio.h>

int main(void)
{
    HAL_Init();
    SystemClock_Config();
    Led_Init();
    Led_On();
    
    while (1)
    {
        Led_On();
        HAL_Delay(1000);
        Led_Off();
        HAL_Delay(1000);
        
    }
    
}
