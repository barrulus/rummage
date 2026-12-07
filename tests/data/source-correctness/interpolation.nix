let x = "${let
  # expression comment
  y = { a = "${"nested"}"; };
in y.a}";
in ''literal ''${not interpolation}
# string content
${let
# expression comment
z = "ok";
in z}
''
# actual comment
