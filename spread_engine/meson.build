project('spreadeng', 'cpp',
  default_options: [
    'cpp_std=c++20',
  ]
)

dpdk = dependency('libdpdk')
cpr_dep = dependency('cpr', required: true)
nlohmann = dependency('nlohmann_json')
flatbuffers_dep = dependency('flatbuffers', required: true)
postgre_dep = dependency('libpqxx', required: true)
zlib_dep = dependency('zlib', required: true)

dpdk_dep = declare_dependency(
  link_args: [
    '-Wl,--whole-archive',
    '-L/usr/local/lib/x86_64-linux-gnu',
    '-lrte_node', '-lrte_graph', '-lrte_pipeline', '-lrte_table',
    '-lrte_pdump', '-lrte_port', '-lrte_fib', '-lrte_pdcp',
    '-lrte_ipsec', '-lrte_vhost', '-lrte_stack', '-lrte_security',
    '-lrte_sched', '-lrte_reorder', '-lrte_rib', '-lrte_mldev',
    '-lrte_regexdev', '-lrte_rawdev', '-lrte_power', '-lrte_pcapng',
    '-lrte_member', '-lrte_lpm', '-lrte_latencystats', '-lrte_jobstats',
    '-lrte_ip_frag', '-lrte_gso', '-lrte_gro', '-lrte_gpudev',
    '-lrte_dispatcher', '-lrte_eventdev', '-lrte_efd', '-lrte_dmadev',
    '-lrte_distributor', '-lrte_cryptodev', '-lrte_compressdev',
    '-lrte_cfgfile', '-lrte_bpf', '-lrte_bitratestats', '-lrte_bbdev',
    '-lrte_acl', '-lrte_timer', '-lrte_hash', '-lrte_metrics',
    '-lrte_cmdline', '-lrte_pci', '-lrte_ethdev', '-lrte_meter',
    '-lrte_net', '-lrte_mbuf', '-lrte_mempool', '-lrte_rcu', '-lrte_ring',
    '-lrte_eal', '-lrte_telemetry', '-lrte_kvargs', '-lrte_log', '-lrte_net_bond',
    '-Wl,--no-whole-archive'
  ]
)

# Build type bazlı seçenekler
cpp_args = []
link_args = ['-lssl', '-lcrypto']
cpp_args += ['-g', '-O1', '-mssse3']
if get_option('buildtype') == 'debug'
 #cpp_args += ['-g', '-O1',  '-mssse3', '-fsanitize=address', '-fno-omit-frame-pointer']
 #cpp_args += ['-g', '-O1', '-mssse3']
 #link_args += ['-fsanitize=address']
else
  #cpp_args += [
  #  '-flto', '-march=native', '-ffast-math', '-mssse3',
  #  '-falign-functions=64', '-falign-loops=64', '-Wl,--gc-sections',
  #  '-Wno-reorder', '-Wno-unused-variable', '-Wno-unused-but-set-variable',
  #  '-O3', '-g0'
  #]
endif

executable('spreadeng',
  sources: [
    'bots/RVTBot.cpp',
    'bots/FRABot.cpp',
    'bots/IndexArbBot.cpp',
    'bots/OctBot.cpp',
    'sp_common.cpp',
    'main.cpp',
    'logger/AsyncLogger.cpp',
    'logger/BinaryLogger.cpp',
    'DSGateway.cpp',
    'spreads/BaseTicket.cpp',
    'glimpse.cpp',
    'ouch_client/SoupBinPacketBuffer.cpp',
    'ouch_client/OuchClient.cpp',
    'AccountManager.cpp',    
    'OrderBook.cpp',
    'Account.cpp',
    'spreads/FF_LM_Runner.cpp',
    'spreads/FF_MM_Runner.cpp',
    'spreads/MM_Runner.cpp',
    'spreads/LM_Runner_v2.cpp',
    'StopOrder.cpp',
    'StopOrderManager.cpp',
    'spreads/ReconcileRunner.cpp',
    'RestoreManager.cpp'
  ],
  dependencies: [cpr_dep, dpdk_dep, nlohmann, flatbuffers_dep, postgre_dep, zlib_dep],
  cpp_args: cpp_args,
  link_args: link_args,
  install: false
)
