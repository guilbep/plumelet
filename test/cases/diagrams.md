```mermaid
graph TD
  a[Box] --> b(Round) & c([Stadium]) & d[[Double]] & e[(Cylinder)]
  b --> f((Circle)); c --> g{Is it<br>a diamond?}
  d --> h{{Hexagon}} --> i[/Lean/]
  g -- yes --> m["Quoted (text) & more"]
  g -. maybe .-> m
  g == no ==> n:::hot
  i ---> a
  %% a comment
  classDef hot fill:#b71c1c,stroke:#000
```

```mermaid
flowchart RL
  A --- B --x C --o D <--> E{ok?}
  E -->|a long text that needs more than one line to be written| A
```

```mermaid
sequenceDiagram
  A->>B: stays code
```

```mermaid
graph TD
  a --> z & y & x
  b --> y & z
  c --> x --> w
  d --> w & v
  w --> a2; v --> a2; a --> a2; a2 --> a
  style a fill:#ffe,stroke:red,stroke-width:3px,color:#123,stroke-dasharray:5 5
  classDef one fill:#00f
  class b,c one
  d["🦊 日本語 é"]:::one
```

```mermaid
graph LR
  a[\leans left\] --o b[/wide at the bottom\] ==> c[\wide at the top/]
  a --> c & d
```

```mermaid
flowchart LR
  U[User] --> web
  subgraph web [Web servers]
    A --> B
    subgraph inner
      C
    end
  end
  web -->|saves| D[(Data)]
  B --> C
```
