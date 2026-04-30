#include "imu.h"
#include "string.h"
#include "i2c_sw.h"
#include "mpu9250.h"

void Sw_I2C_Init()
{
    SW_I2C_initial();
    i2c_port_initial(SW_I2C1);
}

/* Sensor Handler */
MPU9250_t mpu9250;
HAL_StatusTypeDef whoAmI_Check(MPU9250_t *mpu9250);


void mpu9250_init(void)
{
	Sw_I2C_Init();
    MPU9250_Init(&mpu9250, MPU9250_Device_0, ACCEL_SCALE_16G, GYRO_SCALE_2000dps, MAG_SCALE_16bit);
}

void mpu9250_enable_detection(void)
{
	    Enable_MPU9250_MovetionDetection(&mpu9250);
}

void mpu9250_test(void)
{

    while (1)
    {
        MPU9250_ReadAcc(&mpu9250);
        HAL_GPIO_WritePin(GPIOB, GPIO_PIN_7, GPIO_PIN_RESET); //PB7 = 1 LED_ON
	
        printf("acc.x = %0.2f acc.y = %0.2f acc.z= %0.2f ",mpu9250.acc[0],mpu9250.acc[1],mpu9250.acc[2]);
		HAL_Delay(300);
        MPU9250_ReadGyro(&mpu9250);
        printf("gyro.x = %0.2f gyro.y = %0.2f gyro.z= %0.2f ",mpu9250.gyro[0],mpu9250.gyro[1],mpu9250.gyro[2]);

        MPU9250_ReadMag(&mpu9250);
        printf("mag.x = %0.2f mag.y = %0.2f mag.z = %0.2f ",mpu9250.mag[0],mpu9250.mag[1],mpu9250.mag[2]);

        MPU9250_ReadTemperature(&mpu9250);
        printf("Temp = %0.2f\r\n",mpu9250.temp);
        HAL_Delay(300);
    }
}
