import Base

law min_assoc_gen:
  for n: Nat
  for x: Nat
  for c: Nat
  {Nat.min(n, Nat.add(Nat.min(n, x), c)) == Nat.min(n, Nat.add(x, c)) : Nat}

def min_assoc_gen(n, x, c):
  match n x:
    case 0n _:
      {==}
    case 1n+np 0n:
      {==}
    case 1n+np 1n+xp:
      %min_assoc_gen(np, xp, c) : {1n+Nat.min(np, Nat.add(Nat.min(np, xp), c)) == 1n+_ : Nat}
      {==}

law sat8_assoc:
  for a: Nat
  for b: Nat
  for c: Nat
  {Nat.min(8n, Nat.add(Nat.min(8n, Nat.add(a, b)), c)) == Nat.min(8n, Nat.add(Nat.add(a, b), c)) : Nat}

def sat8_assoc(a, b, c):
  min_assoc_gen(8n, Nat.add(a, b), c)

def main() -> IO(Unit):
  do IO<Unit>:
    IO.print("sat8 laws checked\n")
