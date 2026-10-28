/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.h
  * @brief          : Header for main.c file.
  *                   This file contains the common defines of the application.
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

/* Define to prevent recursive inclusion -------------------------------------*/
#ifndef __MAIN_H
#define __MAIN_H

#ifdef __cplusplus
extern "C" {
#endif

/* Includes ------------------------------------------------------------------*/
#include "stm32f4xx_hal.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */

/* USER CODE END Includes */

/* Exported types ------------------------------------------------------------*/
/* USER CODE BEGIN ET */

/* USER CODE END ET */

/* Exported constants --------------------------------------------------------*/
/* USER CODE BEGIN EC */

/* USER CODE END EC */

/* Exported macro ------------------------------------------------------------*/
/* USER CODE BEGIN EM */

/* USER CODE END EM */

/* Exported functions prototypes ---------------------------------------------*/
void Error_Handler(void);

/* USER CODE BEGIN EFP */
void SystemClock_Config(void);
/* USER CODE END EFP */

/* Private defines -----------------------------------------------------------*/
#define Button_Blue_Pin GPIO_PIN_13
#define Button_Blue_GPIO_Port GPIOC
#define SenseQ_1_Pin GPIO_PIN_0
#define SenseQ_1_GPIO_Port GPIOC
#define SenseQ_2_Pin GPIO_PIN_1
#define SenseQ_2_GPIO_Port GPIOC
#define SenseQ_3_Pin GPIO_PIN_2
#define SenseQ_3_GPIO_Port GPIOC
#define SenseQ_4_Pin GPIO_PIN_3
#define SenseQ_4_GPIO_Port GPIOC
#define RESET_Pin GPIO_PIN_0
#define RESET_GPIO_Port GPIOA
#define DC_Pin GPIO_PIN_1
#define DC_GPIO_Port GPIOA
#define USART_TX_Pin GPIO_PIN_2
#define USART_TX_GPIO_Port GPIOA
#define USART_RX_Pin GPIO_PIN_3
#define USART_RX_GPIO_Port GPIOA
#define SCK_Pin GPIO_PIN_5
#define SCK_GPIO_Port GPIOA
#define MISO_Pin GPIO_PIN_6
#define MISO_GPIO_Port GPIOA
#define MOSI_Pin GPIO_PIN_7
#define MOSI_GPIO_Port GPIOA
#define SenseM3_1_Pin GPIO_PIN_4
#define SenseM3_1_GPIO_Port GPIOC
#define SenseM3_2_Pin GPIO_PIN_5
#define SenseM3_2_GPIO_Port GPIOC
#define SW1_Pin GPIO_PIN_10
#define SW1_GPIO_Port GPIOB
#define SW3_Pin GPIO_PIN_12
#define SW3_GPIO_Port GPIOB
#define SW4_Pin GPIO_PIN_13
#define SW4_GPIO_Port GPIOB
#define SW5_Pin GPIO_PIN_14
#define SW5_GPIO_Port GPIOB
#define SW6_Pin GPIO_PIN_15
#define SW6_GPIO_Port GPIOB
#define InQ1_M1_Pin GPIO_PIN_6
#define InQ1_M1_GPIO_Port GPIOC
#define InQ2_M1_Pin GPIO_PIN_7
#define InQ2_M1_GPIO_Port GPIOC
#define InQ3_M2_Pin GPIO_PIN_8
#define InQ3_M2_GPIO_Port GPIOC
#define InQ4_M2_Pin GPIO_PIN_9
#define InQ4_M2_GPIO_Port GPIOC
#define InQ5_M3_Pin GPIO_PIN_8
#define InQ5_M3_GPIO_Port GPIOA
#define InQ6_M3_Pin GPIO_PIN_9
#define InQ6_M3_GPIO_Port GPIOA
#define ChanA_Pin GPIO_PIN_10
#define ChanA_GPIO_Port GPIOA
#define ChanA_EXTI_IRQn EXTI15_10_IRQn
#define TCK_Pin GPIO_PIN_14
#define TCK_GPIO_Port GPIOA
#define ChanB_Pin GPIO_PIN_15
#define ChanB_GPIO_Port GPIOA
#define Enable_M1_Pin GPIO_PIN_10
#define Enable_M1_GPIO_Port GPIOC
#define Enable_M2_Pin GPIO_PIN_11
#define Enable_M2_GPIO_Port GPIOC
#define Enable_M3_Pin GPIO_PIN_12
#define Enable_M3_GPIO_Port GPIOC
#define SW2_Pin GPIO_PIN_2
#define SW2_GPIO_Port GPIOD
#define DRO_1_D_Pin GPIO_PIN_4
#define DRO_1_D_GPIO_Port GPIOB
#define DRO_1_CL_Pin GPIO_PIN_5
#define DRO_1_CL_GPIO_Port GPIOB
#define DRO_1_CL_EXTI_IRQn EXTI9_5_IRQn
#define DRO_2_D_Pin GPIO_PIN_6
#define DRO_2_D_GPIO_Port GPIOB
#define DRO_2_CL_Pin GPIO_PIN_7
#define DRO_2_CL_GPIO_Port GPIOB
#define DRO_2_CL_EXTI_IRQn EXTI9_5_IRQn
#define DRO_3_D_Pin GPIO_PIN_8
#define DRO_3_D_GPIO_Port GPIOB
#define DRO_3_CL_Pin GPIO_PIN_9
#define DRO_3_CL_GPIO_Port GPIOB
#define DRO_3_CL_EXTI_IRQn EXTI9_5_IRQn
/* USER CODE BEGIN Private defines */

// interrupt preemption priorities (NVIC_PRIORITYGROUP_4, 0 = highest), set by
// configure_interrupt_priorities() in main.cpp after the CubeMX initialisation;
// signal generation preempts every other interrupt
#define IRQ_PRIO_SIGGEN		0	// TIM1 update: PWM compare values, must never be late
#define IRQ_PRIO_TICK		3	// SysTick: HAL tick, encoder sampling, USB VCP service
#define IRQ_PRIO_USB		4	// USB OTG FS
#define IRQ_PRIO_EXTI		5	// DRO clock inputs
#define IRQ_PRIO_OTHER		6	// SPI DMA and everything else
#define IRQ_PRIO_SENSE		7	// DMA2 stream 0 / ADC: current sense accumulation, lowest:
								// the BTS7960 sense output is only a rough indication

/* USER CODE END Private defines */

#ifdef __cplusplus
}
#endif

#endif /* __MAIN_H */
