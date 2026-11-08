A resource is an abstract idea, something that processes can use. This can be memory, computation, or files. For our project, we are making a multithreaded resource manager + workload generator. 
- The Resource Manager will manage existing resources and is responsible for allocating, but not deallocating. It can provide resources when asked. 
- The Workload Generator is the asker, it makes things work, simulate a real machine asking the system for resources. This is our main actor which can generate customized traffic.
To make this, we will go from simple to complex, ensuring that the idea works at a level before adding or modifying something in the next one to ensure that it is correct and clear to reason about.

First, we look at the classes we need to make:
- Resource: the main thing being passed around, given by the ResourceManager to Process. Each Resource can only be used by at most one Process at a time.
- Process: the one using the resources. One Process cannot do anything without a Resource, so it has at least 1 Resource, and can use arbitrarily many Resources.
- ResourceManager: the one holding all the resources, responsible for handing out Resources especially when many processes compete for the same resources.
- WorkloadGenerator: the one holding all the processes, responsible for generating and terminating processes. 
The class diagram is shown below:

![Class Diagram](class_diagram.png)

