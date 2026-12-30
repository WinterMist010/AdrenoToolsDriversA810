#include <cassert>
#include <cerrno>
#include <cstdint>
#include <ctime>
#include <string_view>
#define __user
#include "msm_kgsl.h"

struct Physical { int local_fd; };
struct tu_device { Physical *physical_device; };
struct tu_queue { unsigned msm_queue_id; };
static std::string_view scenario;
static int creates, properties, warnings;
#define TU_DEBUG(x) false
#define mesa_logi(...) ((void)0)
#define mesa_logw(...) (++warnings)

static bool debug_get_bool_option(std::string_view option, bool)
{
   assert(option == "TU_KGSL_MAX_POWER");
   return scenario != "off";
}

static int safe_ioctl(int fd, unsigned long op, void *arg)
{
   assert(fd == 5);
   if (op == IOCTL_KGSL_DRAWCTXT_CREATE) {
      auto *req = static_cast<kgsl_drawctxt_create *>(arg);
      unsigned expected = KGSL_CONTEXT_SAVE_GMEM | KGSL_CONTEXT_NO_GMEM_ALLOC | KGSL_CONTEXT_PREAMBLE;
      if (scenario != "off" && creates == 0)
         expected |= KGSL_CONTEXT_PWR_CONSTRAINT;
      assert(req->flags == expected);
      ++creates;
      if ((scenario == "reject" && creates == 1) || scenario == "oom") {
         errno = scenario == "reject" ? EINVAL : ENOMEM;
         return -1;
      }
      req->drawctxt_id = 42;
      return 0;
   }
   assert(op == IOCTL_KGSL_SETPROPERTY);
   ++properties;
   auto *prop = static_cast<kgsl_device_getproperty *>(arg);
   assert(prop->type == KGSL_PROP_PWR_CONSTRAINT);
   auto *constraint = static_cast<kgsl_device_constraint *>(prop->value);
   assert(constraint->context_id == 42 && constraint->type == KGSL_CONSTRAINT_PWRLEVEL);
   assert(static_cast<kgsl_device_constraint_pwrlevel *>(constraint->data)->level == KGSL_CONSTRAINT_PWR_MAX);
   return scenario == "property" ? -1 : 0;
}

#include "queue.inc"

int main(int, char **argv)
{
   scenario = argv[1];
   Physical physical{5};
   tu_device dev{&physical};
   tu_queue queue{};
   const int result = kgsl_submitqueue_new(&dev, &queue);
   assert(result == (scenario == "oom" ? -1 : 0));
   assert(queue.msm_queue_id == (scenario == "oom" ? 0 : 42));
   assert(creates == (scenario == "reject" ? 2 : 1));
   assert(properties == (scenario == "on" || scenario == "property"));
   assert(warnings == (scenario == "reject" || scenario == "property"));
}
