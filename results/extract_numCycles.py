import os
import re
import csv
from pathlib import Path

def extract_numCycles(file_path):
    """从 stats 文件中提取 board.processor.cores.core.numCycles 的值"""
    try:
        with open(file_path, 'r') as f:
            for line in f:
                if line.startswith('board.processor.cores.core.numCycles'):
                    # 格式如: board.processor.cores.core.numCycles 123456
                    parts = line.split()
                    if len(parts) >= 2:
                        return parts[1]  # 返回数值部分
    except Exception as e:
        print(f"Error reading {file_path}: {e}")
    return None

def find_stats_files(base_dirs):
    """在指定目录列表中查找所有匹配 *_stats.txt 的文件"""
    stats_files = []
    for base_dir in base_dirs:
        base_path = Path(base_dir)
        if not base_path.exists():
            print(f"Warning: Directory {base_dir} does not exist, skipping...")
            continue
        
        # 递归查找所有以 _stats.txt 结尾的文件
        for file_path in base_path.glob('**/*_stats.txt'):
            workload_name = file_path.stem  # 去掉 _stats.txt 后缀
            stats_files.append({
                'workload': workload_name,
                'arch': base_dir.split('/')[-1],  # arm 或 riscv
                'file_path': file_path
            })
    return stats_files

def main():
    base_dirs = ['arm', 'riscv']
    output_csv = 'numCycles_results.csv'
    
    print("Searching for stats files...")
    stats_files = find_stats_files(base_dirs)
    
    if not stats_files:
        print("No stats files found!")
        return
    
    results = []
    for item in stats_files:
        print(f"Processing: {item['arch']}/{item['workload']}")
        num_cycles = extract_numCycles(item['file_path'])
        results.append({
            'architecture': item['arch'],
            'workload': item['workload'],
            'numCycles': num_cycles if num_cycles is not None else 'N/A'
        })
    
    # 写入 CSV 文件
    with open(output_csv, 'w', newline='') as csvfile:
        fieldnames = ['architecture', 'workload', 'numCycles']
        writer = csv.DictWriter(csvfile, fieldnames=fieldnames)
        writer.writeheader()
        writer.writerows(results)
    
    print(f"\nResults saved to {output_csv}")
    print(f"Total files processed: {len(results)}")

if __name__ == "__main__":
    main()