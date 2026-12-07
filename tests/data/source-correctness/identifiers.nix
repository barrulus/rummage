let
  fold' = builtins.foldl';
  name'' = 1;
  # actual comment
in fold' (a: b: a + b) name'' [ 2 3 ]
