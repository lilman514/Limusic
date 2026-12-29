project('limusic-mix-preview', 'cpp', default_options: ['cpp_std=c++20', 'warning_level=2'])
qt = dependency('Qt6Core', method: 'cmake', modules: ['Qt6::Core'])
executable('limusic-mix-preview', ['worker.cpp', 'analyze.cpp', 'blend.cpp'], dependencies: qt)
