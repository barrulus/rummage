cat <<EOF
EO\
F
# comment after joined delimiter
cat <<'EOF'
EO\
F
# body
EOF
# actual comment
cat <<END \
ignored-argument
# body
END
# actual comment
