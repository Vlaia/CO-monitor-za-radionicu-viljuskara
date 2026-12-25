# 1. faza: Maven pravi jar, pa na racunaru nije potrebna Java
FROM docker.io/library/maven:3.9-eclipse-temurin-17 AS build
WORKDIR /app

# Prvo samo pom.xml, da se biblioteke ne preuzimaju posle svake izmene koda
COPY pom.xml .
RUN mvn -q -B dependency:go-offline

COPY src ./src
RUN mvn -q -B package -DskipTests

# 2. faza: samo Java i gotov jar
FROM docker.io/library/eclipse-temurin:17-jre
COPY --from=build /app/target/homesec-0.0.1-SNAPSHOT.jar /app.jar
USER 1000
EXPOSE 9091
CMD ["java", "-jar", "/app.jar"]
