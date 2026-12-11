#include "driver/touch_sens_types.h"
#include "driver/touch_version_types.h"
#include "esp_err.h"
#include "freertos/FreeRTOS.h"
#include "esp_log.h"
#include "driver/touch_sens.h"
#include "driver/uart.h"
#include "freertos/projdefs.h"
#include "hal/touch_sens_types.h"
#include "sdkconfig.h"
#include "touch_sens_example_config.h"
#include "esp_sleep.h"

static const char *TAG = "touch_wakeup";

#define EXAMPLE_TOUCH_SAMPLE_CFG_NUM  	   1
#define EXAMPLE_TOUCH_CHANNEL_NUM     	   2
#define EXAMPLE_TOUCH_CHAN_INIT_SCAN_TIMES 3

//Wake up Channels
static int s_channel_id[EXAMPLE_TOUCH_CHANNEL_NUM] = {8,9};

/* This function does the first initial scan to avoid invalid data on channel data
 * Parameters:
 	+sensor handler
	+channel handler
 * Returns:
 	-void
 * Steps:
   1) Enable the touch sensor to do initial scan to initialize channel data
   2) Scan the enable touch channels for several times to make sure initial channel data is stable
   3) Disable touch channel to roll back state
 */
 static void example_touch_do_initial_scanning(touch_sensor_handle_t sens_handle, touch_channel_handle_t chan_handle[])
 {
	//Step 1
	ESP_ERROR_CHECK(touch_sensor_enable(sens_handle));
	
	//Step 2
	for(int i = 0; i < EXAMPLE_TOUCH_CHAN_INIT_SCAN_TIMES; i++){
		ESP_ERROR_CHECK(touch_sensor_trigger_oneshot_scanning(sens_handle, 2000));
	}
	
	//Step 3
	ESP_ERROR_CHECK(touch_sensor_disable(sens_handle));
	
 }

 static bool example_touch_on_active_cb(touch_sensor_handle_t sens_handle, const touch_active_event_data_t *event, void *user_ctx)
 {
	ESP_EARLY_LOGW("touch callback","Channel %d active", (int)event->chan_id);
	return false;
 }
 
 static bool example_touch_on_inactive_cb(touch_sensor_handle_t sens_handle, const touch_inactive_event_data_t *event, void *user_ctx)
 {
	ESP_EARLY_LOGW("touch callback", "Channel %d inactive", (int)event->chan_id);
	return false;
 }






esp_err_t example_touch_wakeup_init()
{
	
	
	
	/*Step 1: Create a new touch sensor controller handler using default sample configuration
	 * this is the hardware configuration that is related to sampling
	 * determines how touch channels sample by:
		-setting the number of charging times
		-charging frequency
		-measurement intervals
		-etc.
	 * needs two items to initialized: a sensor handler and a sensor configuration
	 * the sensor configuration needs a sample configuration
	 */
	
	touch_sensor_handle_t sens_handle = NULL; //need handler of touch sensor
	touch_sensor_sample_config_t sample_cfg[TOUCH_SAMPLE_CFG_NUM] = EXAMPLE_TOUCH_SAMPLE_CFG_DEFAULT(); //sample configuration
	touch_sensor_config_t sens_cfg = TOUCH_SENSOR_DEFAULT_BASIC_CONFIG(EXAMPLE_TOUCH_SAMPLE_CFG_NUM, sample_cfg); //sensor configuration
	ESP_ERROR_CHECK(touch_sensor_new_controller(&sens_cfg, &sens_handle)); //touch sensor controller
	
	
	
	/* Step 2: Create and enable the new touch channels with default configuration
	 * need to create a new touch sensor channel
	 * each touch sensor module has multiple touch channels ---> need to initialize each one
	 * each channel is controlled by the channel handle
	 */
	touch_channel_handle_t chan_handle[EXAMPLE_TOUCH_CHANNEL_NUM]; //channel handler
	touch_channel_config_t chan_cfg = EXAMPLE_TOUCH_CHAN_CFG_DEFAULT();
	
	//initialize each channel
	for (int i = 0; i < EXAMPLE_TOUCH_CHANNEL_NUM; i++){
		ESP_ERROR_CHECK(touch_sensor_new_channel(sens_handle, s_channel_id[i], &chan_cfg,&chan_handle[i]));
		
		//Display touch channel corresponding to the GPIO number
		touch_chan_info_t chan_info = {};
		ESP_ERROR_CHECK(touch_sensor_get_channel_info(chan_handle[i], &chan_info));
		printf("Touch [CH %d] enabled on GPIO %d\n", s_channel_id[i], chan_info.chan_gpio);
		
	}
	
	/* Step 3: Configure the default filter for the touch sensor
	 * needs a filter configuration with the sensor handler
	 */
	 
	touch_sensor_filter_config_t filter_cfg = TOUCH_SENSOR_DEFAULT_FILTER_CONFIG();
	ESP_ERROR_CHECK(touch_sensor_config_filter(sens_handle, &filter_cfg));
	
	/* Optional Step: Initial Scan to initialize touch channel data
     * If not done, channel data in the first read will be invalid 
	 */
	example_touch_do_initial_scanning(sens_handle, chan_handle);
	 
    /* Optional Step: Register Callback functions for light and deep sleep mode
	 */
	touch_event_callbacks_t callbacks = {
		.on_active = example_touch_on_active_cb,
		.on_inactive = example_touch_on_inactive_cb,
	};
	ESP_ERROR_CHECK(touch_sensor_register_callbacks(sens_handle, &callbacks, NULL));
	 
	/* Step 4
	 * Enable the light sleep wake-up with the basic configuration
	 */

	#if CONFIG_EXAMPLE_TOUCH_LIGHT_SLEEP_WAKEUP //default value in Kconfig file
		touch_sleep_config_t slp_cfg = TOUCH_SENSOR_DEFAULT_LSLP_CONFIG();
	#else
	#if CONFIG_EXAMPLE_TOUCH_DEEP_SLEEP_PD
		
		/* Get the channel info to use same active threshold for the sleep channel*/
		touch_chan_info_t chan_info = {};
		ESP_ERROR_CHECK(touch_sensor_get_channel_info(chan_handle[0], &chan_info)));
		
		touch_sleep_config_t slp_cfg = TOUCH_SENSOR_DEFAULT_DSLP_PD_CONFIG(chan_handle[0], chan_info.active_thresh[0]);
		printf("Touch channel %d (GPIO %d) is selected as deep sleep wakeup channel\n", chan_info.chan_id, chan_info.chan_gpio);
		
	#else
		touch_sleep_config_t slp_cfg = TOUCH_SENSOR_DEFAULT_DSLP_CONFIG();
	#endif //DEEP SLEEP
	#endif //LIGHT SLEEP
	
	ESP_ERROR_CHECK(touch_sensor_config_sleep_wakeup(sens_handle, &slp_cfg));
	
	/*Step 5: Enable touch sensor and start continuous scanning before entering light sleep mode*/
	ESP_ERROR_CHECK(touch_sensor_enable(sens_handle));
	ESP_ERROR_CHECK(touch_sensor_start_continuous_scanning(sens_handle));
	
	ESP_LOGI(TAG, "Touch wakeup source is ready");  
	  
    return ESP_OK;

}

void example_prepare_sleep(void)
{
	while (1){
		printf("Entering light sleep mode\n");
		for (int i = 0 ; i < 5; i++){
			printf("%d seconds\n", 5 - i);
			vTaskDelay(pdMS_TO_TICKS(1000));
		}
		
		/*Wait until the UART finishes printing the log*/
		uart_wait_tx_idle_polling(CONFIG_ESP_CONSOLE_UART_NUM);
		
		/*Enter Light Sleep Mode*/
		esp_light_sleep_start();
		
		if(esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_TOUCHPAD)){
			ESP_LOGI(TAG, "Wake up by touch\n");
		}
		else{
			ESP_LOGE(TAG, "Wake up by other source");
			abort();
		}
		
	}
}

void app_main(void)
{
	if(esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_TOUCHPAD))
	{
		ESP_LOGI(TAG,"Wake up by touch\n");
	}
	
	example_touch_wakeup_init();
	
	example_prepare_sleep();
}