/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2021 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "usb_device.h"
#include "adc.h"
#include "dma.h"
#include "iwdg.h"
#include "rtc.h"
#include "spi.h"
#include "tim.h"
#include "usart.h"
#include "gpio.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

// C header go here
extern "C"{
#include "display.h"
#include "ILI9341_Driver.h"
#include "usb_vcp.h"
#include "usb_parser.h"
#include "usbd_cdc_if.h"
}

#include "encoder.hpp"
#include "pushbutton.hpp"
#include "signal_generator.hpp"
#include "menu.hpp"
#include "remote.hpp"
#include <string.h>


/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
#define LCD_ROTATION	1		// landscape, use 3 to turn it by 180°
/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/

/* USER CODE BEGIN PV */
uint32_t encodercount = 0;

uint16_t adc_buffer[6 * 16]; // 16 half words for 3 ADC Channels

Roatry_Encoder encoder;

// SW6 belongs to the encoder
PushButton sw1(SW1_GPIO_Port, SW1_Pin);
PushButton sw2(SW2_GPIO_Port, SW2_Pin);
PushButton sw3(SW3_GPIO_Port, SW3_Pin);
PushButton sw4(SW4_GPIO_Port, SW4_Pin);
PushButton sw5(SW5_GPIO_Port, SW5_Pin);

SignalGenerator siggen;
CurrentSense sense;

Menu menu(sw1, sw2, sw3, sw4, sw5, encoder, siggen, sense);

/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_NVIC_Init(void);
/* USER CODE BEGIN PFP */
static void configure_interrupt_priorities(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

//----------------------------------------------------------------------------------
/// @brief gives the signal generation the highest priority
///
/// CubeMX sets NVIC_PRIORITYGROUP_0 (no preemption, every interrupt waits for the running
/// one) and priority 0 for all interrupts. Group 4 uses all 4 bits for preemption, the
/// TIM1 update interrupt (IRQ_PRIO_SIGGEN) then interrupts every other handler.
/// Call after MX_NVIC_Init(), the settings in main.h replace the CubeMX values.
static void configure_interrupt_priorities(void)
{
	HAL_NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);

	HAL_NVIC_SetPriority(TIM1_UP_TIM10_IRQn, IRQ_PRIO_SIGGEN, 0);
	HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, IRQ_PRIO_SENSE, 0);
	HAL_NVIC_SetPriority(ADC_IRQn, IRQ_PRIO_SENSE, 0);
	HAL_NVIC_SetPriority(SysTick_IRQn, IRQ_PRIO_TICK, 0);
	uwTickPrio = IRQ_PRIO_TICK;			// HAL_InitTick() keeps this priority
	HAL_NVIC_SetPriority(OTG_FS_IRQn, IRQ_PRIO_USB, 0);
	HAL_NVIC_SetPriority(EXTI9_5_IRQn, IRQ_PRIO_EXTI, 0);
	HAL_NVIC_SetPriority(EXTI15_10_IRQn, IRQ_PRIO_EXTI, 0);
	HAL_NVIC_SetPriority(DMA2_Stream3_IRQn, IRQ_PRIO_OTHER, 0);
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{
  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  __HAL_DBGMCU_FREEZE_IWDG();   // stop the watchdog while the core is halted by the debugger

  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */

  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART2_UART_Init();
  MX_SPI1_Init();
  MX_ADC1_Init();
  MX_RTC_Init();
  MX_DMA_Init();
  MX_IWDG_Init();
  MX_USB_DEVICE_Init();

  MX_TIM4_Init();
  MX_TIM2_Init();
  MX_TIM6_Init();
  MX_TIM1_Init();

  /* Initialize interrupts */
  MX_NVIC_Init();
  /* USER CODE BEGIN 2 */
  configure_interrupt_priorities();   // signal generation preempts everything else

  encoder.begin();       // ChanA / ChanB are polled from SysTick from now on

  ILI9341_Init();
  ILI9341_Set_Rotation(LCD_ROTATION);
  menu.splash();

  // TIM1 + TIM8 carrier for Q1 ... Q6; the menu sets waveform, amplitude and frequency,
  // outputs stay off until SW1
  siggen.init();
  siggen.setMode(SIGGEN_SIX_PHASE);
  sense.init();          // ADC1 ... 3 triggered by TIM1 CC3 at the center of the high side on time
  menu.init();
  remote_init(menu, siggen, sense);   // USB commands edit the menu parameters, see remote.hpp

  HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_1);
  HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_2);
  HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_3);
  HAL_TIM_IC_Start_IT(&htim2, TIM_CHANNEL_4);




  /* USER CODE END 2 */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */

  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
	  HAL_IWDG_Refresh(&hiwdg); // kick the dog
	  menu.update();            // SW1, SW3 ... SW6, waveform screens
	  usb_parser_poll();        // USB commands, replies via usb_vcp_send()

  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);
  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_LSI|RCC_OSCILLATORTYPE_HSE
                              |RCC_OSCILLATORTYPE_LSE;
  RCC_OscInitStruct.HSEState = RCC_HSE_BYPASS;
  RCC_OscInitStruct.LSEState = RCC_LSE_ON;
  RCC_OscInitStruct.LSIState = RCC_LSI_ON;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSE;
  RCC_OscInitStruct.PLL.PLLM = 4;
  RCC_OscInitStruct.PLL.PLLN = 180;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 7;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }
  /** Activate the Over-Drive mode
  */
  if (HAL_PWREx_EnableOverDrive() != HAL_OK)
  {
    Error_Handler();
  }
  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}


/**
  * @brief NVIC Configuration.
  * @retval None
  */
static void MX_NVIC_Init(void)
{
  /* ADC_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(ADC_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(ADC_IRQn);
  /* DMA2_Stream0_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(DMA2_Stream0_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(DMA2_Stream0_IRQn);
  /* EXTI9_5_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(EXTI9_5_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI9_5_IRQn);
  /* OTG_FS_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(OTG_FS_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(OTG_FS_IRQn);
  /* EXTI15_10_IRQn interrupt configuration */
  HAL_NVIC_SetPriority(EXTI15_10_IRQn, 0, 0);
  HAL_NVIC_EnableIRQ(EXTI15_10_IRQn);
}

/* USER CODE BEGIN 4 */
void HAL_GPIO_EXTI_Callback(uint16_t GPIO){

	switch(GPIO){
		case DRO_1_CL_Pin:
			
			break;
		case DRO_2_CL_Pin:
			
			break;
		case DRO_3_CL_Pin:
			
			break;
		default:
			//todo errormessage in usb buffer
			break;
	}

}
//----------------------------------------------------------------------------------
/// @brief called every 1 ms from SysTick_Handler via HAL_SYSTICK_IRQHandler()
extern "C" void HAL_SYSTICK_Callback(void){
	encoder.tick();		// debounce and decode ChanA / ChanB
}
/* USER CODE END 4 */

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}

#ifdef  USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */

