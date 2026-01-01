LSM Tree: Log-Structured Merge-Tree（日志结构合并树）

Log-Structured：借鉴日志文件系统的设计理念，写入操作均采用追加实现
Merge：定期将多个小数据文件合并成大文件，通过合并清理过期数据+减少重复数据
Tree：数据按层级组织，形成类似树状结构，不同层级存储不同大小的数据文件

核心思想：
- 顺序写入 👉 随机写入（Log-Structured）
- 写放大 👉 写入性能（Merge）

在level0中查找tranc_id在哪个sst
LSMEngine::sst_get_
tranc_id 横跨两个sst？

在sst中查找key在哪个block
LSMEngine::get_val_from_sst_
sst_ptr->find_block_idx(key);
key 横跨两个block？
