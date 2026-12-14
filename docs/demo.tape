Output "docs/assets/demo.gif"

Set Shell "bash"
Set FontSize 13
Set Width 1140
Set Height 520
Set Padding 20
Set Framerate 24
Set Theme "Catppuccin Mocha"

Hide
Type "export PS1='$ '"
Enter
Type "clear"
Enter
Sleep 300ms
Show

Type "# 1. Run offline CDO, Data Service, Monitoring & property tests"
Enter
Sleep 350ms
Type "./build-bench/tests/ncei_tests --gtest_filter='CdoAuditTest.*:DataServiceAuditTest.*:MonitoringAuditTest.*:DateRangeProperties.*:RateLimiterProperties.*'"
Enter
Sleep 1800ms

Type "# 2. Offline Glaze v9.1.0 CDO parse throughput check"
Enter
Sleep 350ms
Type "./build-bench/tests/ncei_parse_benchmark"
Enter
Sleep 1200ms

Type "# 3. Google Benchmark suite (throughput + allocation counters)"
Enter
Sleep 350ms
Type "./build-bench/benchmarks/ncei_benchmarks --benchmark_filter='BM_CdoStations|BM_DataServiceCsv' --benchmark_min_time=0.05s 2>/dev/null"
Enter
Sleep 2400ms

Screenshot "docs/assets/demo-preview.png"
Sleep 700ms
