project('eightbus', 'cpp', version: '0.7.1',
        meson_version: '>= 1.1',
        default_options: ['cpp_std=c++20', 'warning_level=3', 'buildtype=debugoptimized'])

qt_core = dependency('qt6', modules: ['Core'])
qt_net = dependency('qt6', modules: ['Network'])
qt_dbus = dependency('qt6', modules: ['DBus'])
pipewire = dependency('libpipewire-0.3', version: '>= 1.4', include_type: 'system')
catch2 = dependency('catch2-with-main', version: '>= 3', required: false)
# Arch's package gives its version as "unknown", so look for a function that 0.2 introduced instead.
rnnoise = dependency('rnnoise')
if not meson.get_compiler('cpp').has_function('rnnoise_model_from_filename', dependencies: rnnoise)
  error('RNNoise 0.2 or newer is needed')
endif
threads = dependency('threads')
dl = meson.get_compiler('cpp').find_library('dl', required: false)

add_project_arguments('-DEIGHTBUS_VERSION="' + meson.project_version() + '"', language: 'cpp')
bindir = get_option('prefix') / get_option('bindir')
add_project_arguments('-DEIGHTBUS_BINDIR="' + bindir + '"', language: 'cpp')
inc = include_directories('src')

core_lib = static_library('eightbuscore',
  'src/protocol/params.cpp', 'src/dsp/mixer.cpp', 'src/dsp/processors.cpp',
  'src/dsp/denoiser.cpp', 'src/dsp/resampler.cpp', 'src/dsp/pitch.cpp', 'src/dsp/effects.cpp',
  'src/media/wav.cpp', 'src/media/recorder.cpp', 'src/media/vban.cpp', 'src/media/network.cpp',
  include_directories: inc, dependencies: [rnnoise, threads])
core = declare_dependency(link_with: core_lib, include_directories: inc, dependencies: threads)

# Compile Engine::process in each consumer so its RtScope sees that target's guard flags.
engine_src = files('src/engine/engine.cpp')
# Replaces malloc, free and mutex locking, so it is linked only where it is wanted.
guard_on = declare_dependency(sources: files('src/engine/rt_guard.cpp'),
  compile_args: '-DEIGHTBUS_RT_CHECK', dependencies: dl)
guard = get_option('rt_check') ? guard_on : declare_dependency()

qt6 = import('qt6')
daemon_moc = qt6.compile_moc(headers: ['src/daemon/graph.hpp', 'src/daemon/assignments.hpp', 'src/daemon/server.hpp', 'src/daemon/console.hpp', 'src/daemon/extras.hpp', 'src/daemon/hotkeys.hpp'],
  include_directories: inc, dependencies: [qt_core, qt_net, qt_dbus])
daemon_src = files('src/daemon/graph.cpp', 'src/daemon/console.cpp', 'src/daemon/server.cpp', 'src/daemon/state.cpp',
  'src/daemon/extras.cpp', 'src/daemon/hotkeys.cpp', 'src/daemon/identity.cpp', 'src/daemon/assignments.cpp')

eightbusd = executable('eightbusd', 'src/daemon/main.cpp', engine_src, daemon_src, daemon_moc,
  include_directories: inc, dependencies: [core, qt_core, qt_net, qt_dbus, pipewire, guard], install: true)
eightbusctl = executable('eightbusctl', 'src/cli/main.cpp',
  include_directories: inc, dependencies: [core, qt_core, qt_net], install: true)

qt_quick = dependency('qt6', modules: ['Core', 'Gui', 'Network', 'Qml', 'Quick'])
ui_src = [files('src/ui/desk.cpp', 'src/ui/icons.cpp'),
  qt6.compile_moc(headers: 'src/ui/desk.hpp', include_directories: inc, dependencies: qt_quick),
  qt6.compile_resources(sources: 'src/ui/ui.qrc')]
desktop = dependency('qt6', modules: ['Widgets', 'DBus'])
eightbus = executable('eightbus', 'src/ui/main.cpp', ui_src,
  qt6.compile_moc(sources: 'src/ui/main.cpp', dependencies: desktop),
  include_directories: inc, dependencies: [core, qt_quick, desktop], install: true)
executable('shot', 'tests/ui/shot.cpp', ui_src,
  include_directories: inc, dependencies: [core, qt_quick], build_by_default: false)

executable('window-test', 'tests/ui/window_test.cpp', ui_src,
  qt6.compile_moc(sources: 'tests/ui/window_test.cpp', include_directories: inc, dependencies: qt_quick),
  include_directories: inc, dependencies: [core, qt_quick, dependency('qt6', modules: ['Core', 'Gui', 'Test'], private_headers: true)], build_by_default: false)

configure_file(input: 'data/eightbus.service.in', output: 'eightbus.service',
  configuration: {'bindir': bindir}, install_dir: get_option('prefix') / 'lib/systemd/user')
# Switched on for every user, the way PipeWire's own services are. 'systemctl --user mask' opts out.
install_symlink('eightbus.service', pointing_to: '../eightbus.service',
  install_dir: get_option('prefix') / 'lib/systemd/user/default.target.wants')
install_data('data/eightbus.desktop', install_dir: get_option('datadir') / 'applications')
install_data('data/eightbus.svg', install_dir: get_option('datadir') / 'icons/hicolor/scalable/apps')

qml_runner = find_program('qmltestrunner6', '/usr/lib/qt6/bin/qmltestrunner', required: false)
if qml_runner.found()
  test('routing-ui', qml_runner, args: ['-input', meson.current_source_dir() / 'tests/qml'],
       env: ['QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software'])
endif

if catch2.found()
  unit = executable('unit-tests', engine_src, 'tests/test_params.cpp', 'tests/test_mixer.cpp', 'tests/test_processors.cpp', 'tests/test_effects.cpp', 'tests/test_engine.cpp',
    'tests/test_media.cpp',
    'tests/test_state.cpp', 'src/daemon/state.cpp', 'tests/test_identity.cpp', 'tests/test_routing.cpp', 'tests/test_cycle_watch.cpp', 'tests/test_profiles.cpp', 'tests/test_buffer.cpp', 'src/daemon/identity.cpp',
    include_directories: inc, dependencies: [core, qt_core, catch2, threads, guard_on])
  test('unit', unit, timeout: 180)
endif

executable('apps-window-test', 'tests/ui/apps_window_test.cpp', ui_src,
  qt6.compile_moc(sources: 'tests/ui/apps_window_test.cpp', include_directories: inc, dependencies: qt_quick),
  include_directories: inc, dependencies: [core, qt_quick, dependency('qt6', modules: ['Test'])], build_by_default: false)
executable('latency-probe', 'tests/integration/latency_probe.cpp', include_directories: inc, dependencies: pipewire, build_by_default: false)
executable('tap', 'tests/integration/tap.cpp', include_directories: inc, dependencies: pipewire, build_by_default: false)
executable('tonegen', 'tests/integration/tonegen.cpp', include_directories: inc, dependencies: pipewire, build_by_default: false)
executable('roundtrip', 'tests/hardware/roundtrip.cpp', dependencies: pipewire, build_by_default: false)
executable('midi-source', 'tests/integration/midi_source.cpp', dependencies: pipewire, build_by_default: false)
executable('fake-portal', 'tests/integration/fake_portal.cpp',
  dependencies: [qt_core, qt_dbus], build_by_default: false)
