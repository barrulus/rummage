const x = `outer ${
// interpolation comment
`inner ${
/* interpolation comment */
1
} tail`
} end`;
// actual comment
const y = `/* string
// string
*/`;
// actual comment
