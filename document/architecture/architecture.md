![Class Diagram](class_diagram.png)

## 1. Overview

This system is designed to simulate and manage resource usage in a multithreaded environment. Its main goal is to explore common concurrency problems, including:

- **Deadlock**: Threads wait for resources held by each other, preventing further progress.
- **Livelock**: Threads remain active but fail to make meaningful progress.
- **Starvation**: A thread waits for a resource for an extended period because other threads repeatedly get access to it.

The system is organized into several classes, each responsible for a specific part of the process. This separation makes the design easier to understand, maintain, and extend.

The main components are:

| Component | Responsibility |
|---|---|
| Worker | Executes tasks in separate threads. |
| WorkloadGenerator | Generates different workload scenarios. |
| Resource | Represents an individual shared resource. |
| ResourceManager | Handles resource allocation and release. |
| AllocationPolicy | Defines the resource allocation strategy. |
| WaitForGraph | Tracks waiting relationships between threads. |
| Detector | Detects deadlock, livelock, and starvation. |
| RecoveryEngine | Handles recovery actions when problems occur. |

## 2. Class Design

### 2.1. Worker

The `Worker` class represents a thread that performs tasks in the system.

**Attributes:**

| Attribute | Description |
|---|---|
| `thread_id` | Unique identifier of the worker. |
| `retry` | Number of retry attempts. |
| `yield` | Number of times the worker yields execution. |
| `has_made_progress` | Indicates whether the worker has made progress. |
| `generator` | Pointer to the WorkloadGenerator used to obtain workloads. |

**Methods:**

- `start()`: Starts the worker thread.
- `run()`: Contains the main execution logic.

**Design rationale:**

Worker is separated from workload generation and resource management. Its main responsibility is to execute tasks, while other components handle what tasks should be performed and how resources are managed.

### 2.2. WorkloadGenerator

The `WorkloadGenerator` class creates different workload scenarios for testing the system.

**Attributes:**

| Attribute | Description |
|---|---|
| `rm` | Pointer to the ResourceManager. |
| `adversarialMode` | Controls adversarial workload generation. |

**Methods:**

- `generateDeadlock()`: Generates a workload that can lead to deadlock.
- `generateLivelock()`: Generates a workload that can lead to livelock.
- `generateStarvation()`: Generates a workload that can lead to starvation.
- `generateLowTraffic()`: Generates a workload with low resource contention.
- `generateHighTraffic()`: Generates a workload with high resource contention.

**Design rationale:**

Different workloads allow us to test the system under different conditions. By keeping workload generation separate from Worker, we can introduce new testing scenarios without changing the worker's execution logic.

### 2.3. Resource

The `Resource` class represents an individual resource that can be shared between multiple threads.

**Attributes:**

| Attribute | Description |
|---|---|
| `resource_id` | Unique identifier of the resource. |
| `mutex` | Mutex used to control access to the resource. |
| `owner_thread_id` | ID of the thread currently holding the resource. |

**Methods:**

- `lock()`: Locks the resource.
- `unlock()`: Releases the resource lock.

**Design rationale:**

Each resource manages its own locking mechanism and ownership information. This keeps resource-level operations simple and allows ResourceManager to manage multiple resources through a common interface.

### 2.4. ResourceManager

The `ResourceManager` class is responsible for managing all resources in the system.

**Attributes:**

| Attribute | Description |
|---|---|
| `resources` | List of available resources. |
| `policy` | Pointer to the current AllocationPolicy. |
| `wfg` | Pointer to the WaitForGraph. |

**Methods:**

- `acquire(thread_id, resource_id)`: Handles resource acquisition requests.
- `release(thread_id, resource_id)`: Handles resource release requests.
- `setPolicy(newPolicy)`: Changes the current allocation policy.

**Design rationale:**

ResourceManager acts as the central point for resource allocation and release. Instead of allowing workers to manage resources directly, all requests go through this class.

It also coordinates with WaitForGraph to maintain waiting relationships between threads.

The `setPolicy()` method allows the allocation strategy to be changed without modifying the internal resource management logic.

### 2.5. AllocationPolicy

`AllocationPolicy` is an interface that defines how resource allocation should be handled.

**Methods:**

- `requestResource(rm, thread_id, resource_id)`: Defines how a resource request is processed.
- `releaseResource(rm, thread_id, resource_id)`: Defines how a resource is released.

The `examplePolicy` class implements this interface and provides a concrete allocation strategy.

**Design rationale:**

Different scenarios may require different resource allocation strategies. Using an interface allows us to introduce new policies without modifying ResourceManager.

For example, future implementations could include:

- FIFO-based allocation.
- Priority-based allocation.
- Custom allocation strategies for testing.

This design follows the **Strategy Design Pattern**, making the allocation mechanism more flexible and extensible.

### 2.6. WaitForGraph

The `WaitForGraph` class represents the waiting relationships between threads. It is mainly used for deadlock detection.

Each node represents a thread, and each directed edge represents a waiting relationship.

For example:

```text
T1 → T2 → T3 → T1
```

This means:

- T1 is waiting for a resource held by T2.
- T2 is waiting for a resource held by T3.
- T3 is waiting for a resource held by T1.

This cycle indicates a deadlock under the single-instance resource model.

**Attributes:**

| Attribute | Description |
|---|---|
| `adj` | Adjacency matrix representing the graph. |
| `wfgLock` | Mutex protecting concurrent graph access. |

**Methods:**

- `init()`: Initializes the graph.
- `destroy()`: Releases graph-related resources.
- `addEdge(waiter_tid, owner_tid)`: Adds a waiting relationship.
- `removeEdge(waiter_tid, owner_tid)`: Removes a waiting relationship.
- `clear()`: Removes all graph edges.
- `detectCycle(...)`: Checks whether the graph contains a cycle.

**Design rationale:**

WaitForGraph is separated from ResourceManager because tracking waiting relationships and detecting cycles are different responsibilities from managing resource ownership.

Using an adjacency matrix also provides a straightforward way to represent relationships between a fixed number of threads.

### 2.7. Detector

The `Detector` class monitors the system and identifies potential concurrency problems.

**Attributes:**

| Attribute | Description |
|---|---|
| `wfg` | Pointer to the WaitForGraph. |

**Methods:**

- `detectDeadlock()`: Checks the WaitForGraph for cycles.
- `detectLivelock(worker, count)`: Examines worker activity and progress.
- `detectStarvation(rm)`: Examines resource allocation and waiting conditions.

**Design rationale:**

Detection logic is kept separate from resource management and workload execution.

This allows the system to monitor different types of problems independently.

For deadlock detection, Detector uses WaitForGraph to identify cycles. For livelock and starvation detection, it examines worker activity and resource allocation information.

### 2.8. RecoveryEngine

The `RecoveryEngine` class is responsible for handling recovery operations when the system encounters a deadlock.

In a general resource management architecture, recovery can be handled through several approaches:

- `cancelVictim(thread_id)`: Terminates a selected thread to break the deadlock.
- `rollback(thread_id)`: Restores a thread to a previous state, allowing it to retry its execution.
- `preemptResource(resource_id)`: Reclaims a resource from its current owner when it is safe to do so.

**Implementation in this project:**

Although the architecture considers multiple recovery strategies, our current implementation focuses only on `cancelVictim()`.
When a deadlock is detected, the system selects a victim thread, terminates it, and releases its held resources. The system then rebuilds the execution state from the beginning, allowing the remaining workers to continue.
We chose this approach because it is simpler to implement and provides a straightforward way to demonstrate deadlock recovery without requiring additional mechanisms such as checkpointing or safe resource preemption.
The `rollback()` and `preemptResource()` methods are considered possible extensions for future development rather than features implemented in the current version.

## 3. Class Relationships

The classes are connected based on their responsibilities:

| Relationship | Purpose |
|---|---|
| Worker → WorkloadGenerator | Workers use generated workloads to perform tasks. |
| WorkloadGenerator → ResourceManager | Workload generation interacts with resource allocation and release. |
| ResourceManager → Resource | ResourceManager manages a collection of resources. |
| ResourceManager → AllocationPolicy | ResourceManager delegates allocation decisions to the current policy. |
| `examplePolicy` → AllocationPolicy | examplePolicy implements the allocation interface. |
| ResourceManager → WaitForGraph | ResourceManager updates waiting relationships when threads block or unblock. |
| Detector → WaitForGraph | Detector reads and scans the graph for cycles. |
| Detector → Worker | Detector examines worker activity and progress metrics. |
| Detector → ResourceManager | Detector examines resource allocation and waiting information. |
| RecoveryEngine → ResourceManager | RecoveryEngine performs recovery actions through resource management. |

## 4. System Workflow

The main workflow can be divided into the following stages.

### Workload Generation
WorkloadGenerator creates different scenarios, such as deadlock, livelock, starvation, low traffic, and high traffic.

### Task Execution
Workers execute the generated workloads and request resources through ResourceManager.

### Resource Management
ResourceManager processes resource acquisition and release requests.
When a resource is unavailable, the system tracks the waiting relationship through WaitForGraph.

### Problem Detection
Detector periodically examines the system:

- WaitForGraph is checked for cycles to identify deadlocks.
- Worker activity and progress are examined to identify potential livelocks.
- Resource allocation and waiting conditions are examined to identify potential starvation.

### Recovery
When a problem is detected, RecoveryEngine can perform an appropriate recovery action.
Depending on the situation, this may involve cancelling a victim thread, rolling back its execution, or safely reclaiming a resource.
The system then updates resource ownership and waiting relationships so that other workers can continue.