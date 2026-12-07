# Smart Heat Management System

**Who rests, when, and where.** A break planner for construction sites in the UAE summer.

Heat-safety apps remind workers to take a break. This system **plans** the breaks. Every 15 minutes it:

1. sends anyone who has been in the sun too long to rest first,
2. shares extra breaks fairly using a rota,
3. sends each worker to the nearest shade point that still has free places,
4. enforces the UAE midday break (15 June – 15 September, 12:30 – 15:00), and
5. records every break in a log that can be downloaded.

![Dashboard](assets/dashboard.png)

**Live demo:** https://phenomenal-lily-656d74.netlify.app

---

## Features

| Page | What it does |
|---|---|
| **Dashboard** | Live numbers, site map, conditions (date, time, temperature), *Plan next round*, round plan with routes to shade |
| **Workers** | Worker list with search (name, crew or ID), sorting, and add / edit / remove |
| **Site map** | Route to the nearest shade, shade coverage check, closing paths, adding shade points |
| **Break log** | Every break with date, time and reason; newest or oldest first; undo; CSV download |
| **Rota** | The fair break order, shown as a ring |
| **How it works** | The data structure behind each feature, a drawing of the ID tree, and a speed test |

Data is saved in the browser. *Reset to sample data* (bottom of every page) restores the demo.

## Data structures and algorithms

All data structures are written by hand (no built-in lists, maps or sorting), in both JavaScript and C++.

| Feature | Data structure / algorithm | Cost |
|---|---|---|
| Worker list | Singly linked list (with tail pointer) | Add O(1), remove O(n) |
| Break log with undo | Doubly linked list | Append and undo O(1) |
| Fair break rota | Circular linked list | Next in turn O(1) |
| Find a worker by ID | Binary search tree | O(log n) average |
| Site map | Graph (adjacency list) | Space O(V + E) |
| Route to nearest free shade | Breadth-first search | O(V + E) |
| Zones too far from shade | Multi-source BFS | O(V + E) |
| Zones cut off by a closed path | Depth-first search | O(V + E) |
| Who rests first | Insertion sort | O(n²), close to O(n) when nearly sorted |
| Search by name or crew | Linear search | O(n) |
| Speed test | Binary search, bubble sort | O(log n), O(n²) |

One break round costs **O(n + d² + k(V + E))**: one pass over the n workers, insertion sort of the d workers due a break, and one BFS for each of the k workers sent to rest.

## Project structure

```
smart-heat-management-system/
├── website/                 Web version (open index.html)
│   ├── index.html           Pages
│   ├── css/style.css        Styles
│   └── js/
│       ├── data.js          Sample site map and workers (fictional)
│       ├── structures.js    Linked lists, BST, graph, BFS/DFS, search and sort
│       └── app.js           Break-round logic, pages, saving
├── cpp/                     Console version (C++17)
│   ├── smart_heat_management.cpp
│   ├── sample_input.txt     Keys typed in the sample run
│   └── sample_output.txt    Output of that run
├── documents/               Project proposal, report, complexity analysis, CLO demonstration
└── assets/                  Screenshot for this README
```

## Run the website

Open `website/index.html` in any modern browser. No install, server or internet connection is needed.

To put it online, drag the `website` folder onto [Netlify Drop](https://app.netlify.com/drop), or enable GitHub Pages for this repository.

## Run the C++ version

```bash
cd cpp
g++ -std=c++17 -O2 -Wall -Wextra -o smart_heat smart_heat_management.cpp
./smart_heat                       # Windows: smart_heat.exe
./smart_heat < sample_input.txt    # repeat the sample run
```

The menu covers the same features: plan a round, worker register, search, sort, break rota and log, site map, settings, ID index, performance lab and a Big-O summary.

## Rules used

| Rule | Value | Source |
|---|---|---|
| Midday break | 15 June – 15 September, 12:30 – 15:00 | UAE Ministry of Human Resources and Emiratisation |
| Fine for breaking it | Dh5,000 per worker, up to Dh50,000 | MoHRE |
| Break due after | 30 min at 40 °C+, 45 min at 35–39 °C, 60 min below 35 °C | Example site policy (changeable) |
| Shade within reach | No more than 2 path links away | Example site policy |

The sample workers and site are fictional. The system plans breaks; it does not measure health. Anyone who feels unwell should always stop.

---

**Course:** DBTE 7544 Data Structures, Continuous Assessment 4 · Symbiosis International University, Dubai
**Author:** Joel Nebu (PRN 25070721007)
