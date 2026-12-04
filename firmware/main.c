#include <stdbool.h>

#include "sl_component_catalog.h"
#include "sl_system_init.h"
#include "sl_system_process_action.h"
#if defined(SL_CATALOG_POWER_MANAGER_PRESENT)
#include "sl_power_manager.h"
#endif

int main(void)
{
  sl_system_init();

  while (true) {
    sl_system_process_action();
#if defined(SL_CATALOG_POWER_MANAGER_PRESENT)
    sl_power_manager_sleep();
#endif
  }
}
