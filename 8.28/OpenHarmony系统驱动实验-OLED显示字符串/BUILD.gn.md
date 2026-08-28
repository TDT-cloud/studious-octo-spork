static\_library("I2c\_Ssd1306")

{

&#x20;   sources =\[

&#x20;       "I2c\_Ssd1306.c",

&#x20;       "src/hal\_bsp\_ssd1306.c"

&#x20;   ]

&#x20;   include\_dirs = \[

&#x20;       "//utils/native/lite/include",

&#x20;       "//kernel/liteos\_m/components/cmsis/2.0",

&#x20;       "//base/iot\_hardware/interfaces/kits/wifiiot\_lite",

&#x20;       "include"

&#x20;   ]

}

