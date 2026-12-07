SELECT E'escaped\' quote
-- string
end';
-- actual comment
SELECT $tag$
-- string
$tag$;
/* outer
/* nested */
end */
