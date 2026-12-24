mps_sources = [
  'bus.c',
  'cpufreq.c',
  'cpufreq_device.c',
  'cpuset.c',
  'devfreq.c',
  'devfreq_device.c',
  'freq_device.c',
  'kernel_settings.c',
  'logind.c',
  'main.c',
  'manager.c',
  'power_button.c',
  'rtc_alarm.c',
  'ufs.c',
  '../common/services.c',
  '../common/utils.c'
]

mps_deps = [
  dependency('glib-2.0'),
  dependency('gio-2.0'),
  dependency('gio-unix-2.0')
]

if wifi_enabled
  mps_deps += [ dependency('libnl-genl-3.0') ]
  mps_sources += [ 'wifi.c' ]
endif

executable('mobile-power-saver', mps_sources,
  dependencies: mps_deps,
  install_dir: libexec_dir,
  install: true,
)
