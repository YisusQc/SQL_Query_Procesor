SELECT nombre, edad
FROM estudiantes
WHERE edad >= 18 AND promedio > 14.5 OR
activo = true AND edad > 17;

