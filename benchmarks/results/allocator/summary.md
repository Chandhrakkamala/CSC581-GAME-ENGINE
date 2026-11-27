### capacity 1024, 20000 frames, 5 trials

| Mode | Create + destroy (ms) | vs heap | Iterate (ms) | vs heap | Heap allocations | Chunks added / freed | Peak KB |
|---|---|---|---|---|---|---|---|
| Heap (new/delete) | 74.75 ± 2.25 | 1.00× | 12.65 ± 0.38 | 1.00× | 950,000 | 0 / 0 | 48.0 |
| Fixed pool | 16.61 ± 1.12 | 4.50× faster | 24.22 ± 1.20 | 1.91× slower | 70,083 | 1 / 0 | 49.5 |
| Chunked pool | 12.94 ± 0.99 | 5.78× faster | 22.74 ± 1.87 | 1.80× slower | 0 | 165 / 160 | 54.0 |

### capacity 4096, 20000 frames, 5 trials

| Mode | Create + destroy (ms) | vs heap | Iterate (ms) | vs heap | Heap allocations | Chunks added / freed | Peak KB |
|---|---|---|---|---|---|---|---|
| Heap (new/delete) | 75.36 ± 3.22 | 1.00× | 59.61 ± 2.03 | 1.00× | 950,000 | 0 / 0 | 153.7 |
| Fixed pool | 20.43 ± 0.43 | 3.69× faster | 82.32 ± 1.87 | 1.38× slower | 96,960 | 1 / 0 | 154.7 |
| Chunked pool | 13.00 ± 0.27 | 5.80× faster | 67.34 ± 2.21 | 1.13× slower | 0 | 83 / 78 | 168.0 |

Values are mean ± sample standard deviation across trials.
